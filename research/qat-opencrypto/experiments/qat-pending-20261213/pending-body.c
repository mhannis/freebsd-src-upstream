/* pending_mtx protects admission and one-owner state, never DMA preparation. */
static void
qat_pending_kick_locked(struct qat_ocf_instance *inst)
{
	mtx_assert(&inst->pending_mtx, MA_OWNED);
	if (inst->pending_count == 0 || inst->pending_busy || inst->pending_running ||
	    inst->pending_notified)
		return;
	inst->pending_notified = true;
	inst->pending_kicks++;
	taskqueue_enqueue_timeout(inst->pending_tq, &inst->pending_task, 0);
}

/* Called by the sole owner after attempt; it never dereferences a submitted crp. */
static void
qat_pending_finish(struct qat_ocf_instance *inst, struct cryptop *crp,
    struct qat_ocf_cookie *cookie, int error)
{
	mtx_lock(&inst->pending_mtx);
	KASSERT(inst->pending_busy, ("QAT queue owner missing"));
	if (error == ERESTART) {
		KASSERT(inst->pending_count < QAT_PENDING_MAX, ("QAT retry slot lost"));
		inst->pending_head = (inst->pending_head + QAT_PENDING_MAX - 1) % QAT_PENDING_MAX;
		inst->pending[inst->pending_head] = crp;
		inst->pending_count++;
		inst->pending_cookie = cookie;
		inst->pending_retries++;
		inst->pending_highwater = MAX(inst->pending_highwater, inst->pending_count);
		/* Always retain an independent earliest recovery deadline. */
		taskqueue_enqueue_timeout(inst->pending_tq, &inst->pending_task, -1);
	} else if (error == 0) {
		inst->pending_submitted++;
	} else {
		inst->pending_errors++;
	}
	inst->pending_busy = false;
	if (error != ERESTART || inst->pending_generation != inst->pending_attempt_generation)
		qat_pending_kick_locked(inst);
	mtx_unlock(&inst->pending_mtx);
	if (error != 0 && error != ERESTART) {
		crp->crp_etype = error;
		crypto_done(crp);
	}
}

static void
qat_pending_worker(void *arg, int pending)
{
	struct qat_ocf_instance *inst = arg;
	struct cryptop *crp;
	struct qat_ocf_cookie *cookie;
	int error;

	mtx_lock(&inst->pending_mtx);
	inst->pending_notified = false;
	inst->pending_running = true;
	inst->pending_runs++;
	mtx_unlock(&inst->pending_mtx);
	/* Bound each invocation. One worker per instance avoids a shared bottleneck. */
	for (u_int budget = 0; budget < 64; budget++) {
		mtx_lock(&inst->pending_mtx);
		if (inst->pending_busy || inst->pending_count == 0) {
			inst->pending_running = false;
			mtx_unlock(&inst->pending_mtx);
			return;
		}
		inst->pending_busy = true;
		inst->pending_attempt_generation = inst->pending_generation;
		crp = inst->pending[inst->pending_head];
		inst->pending[inst->pending_head] = NULL;
		inst->pending_head = (inst->pending_head + 1) % QAT_PENDING_MAX;
		inst->pending_count--;
		cookie = inst->pending_cookie;
		inst->pending_cookie = NULL;
		mtx_unlock(&inst->pending_mtx);
		error = qat_ocf_attempt(inst->softc->sc_dev, crp, &cookie, true);
		qat_pending_finish(inst, crp, cookie, error);
		if (error == ERESTART) {
			mtx_lock(&inst->pending_mtx);
			inst->pending_running = false;
			if (inst->pending_generation != inst->pending_attempt_generation)
				qat_pending_kick_locked(inst);
			/* The independent timer also covers failures without completions. */
			mtx_unlock(&inst->pending_mtx);
			return;
		}
	}
	mtx_lock(&inst->pending_mtx);
	inst->pending_running = false;
	qat_pending_kick_locked(inst);
	mtx_unlock(&inst->pending_mtx);
}

static int
qat_ocf_process(device_t dev, struct cryptop *crp, int hint)
{
	struct qat_ocf_softc *sc = device_get_softc(dev);
	struct qat_ocf_dsession *ds = crypto_get_driver_session(crp->crp_session);
	struct qat_ocf_instance *inst = ds->qatInstance;
	struct qat_ocf_cookie *cookie = NULL;
	bool local, queued;
	u_int cap;
	int error;

	error = qat_ocf_check_input(dev, crp);
	if (error != 0)
		goto done;
	mtx_lock(&inst->pending_mtx);
	local = atomic_load_int(&qat_pending_enable) != 0 ||
	    inst->pending_busy || inst->pending_count != 0;
	if (local) {
		cap = MAX(1, MIN(atomic_load_int(&qat_pending_limit), QAT_PENDING_MAX));
		if (inst->pending_count + inst->pending_busy >= cap) {
			inst->pending_full++;
			mtx_unlock(&inst->pending_mtx);
			/* Terminal admission failure, never hidden EAGAIN redispatch. */
			error = ENOBUFS;
			goto done;
		}
		inst->pending_admitted++;
		queued = inst->pending_busy || inst->pending_count != 0 ||
		    atomic_load_int(&qat_pending_force) != 0;
		if (queued) {
			inst->pending[(inst->pending_head + inst->pending_count) % QAT_PENDING_MAX] = crp;
			inst->pending_count++;
			inst->pending_highwater = MAX(inst->pending_highwater, inst->pending_count);
			qat_pending_kick_locked(inst);
			mtx_unlock(&inst->pending_mtx);
			return 0;
		}
		inst->pending_busy = true;
		inst->pending_attempt_generation = inst->pending_generation;
	}
	mtx_unlock(&inst->pending_mtx);
	error = qat_ocf_attempt(dev, crp, &cookie, local);
	if (local) {
		qat_pending_finish(inst, crp, cookie, error);
		return 0;
	}
	if (error == 0)
		return 0;
	if (error == ERESTART) {
		if (qat_native_backpressure) {
			qat_ocf_retry_later(sc);
			return ERESTART;
		}
		error = EAGAIN;
	}
done:
	crp->crp_etype = error;
	crypto_done(crp);
	return 0;
}

static int
qat_pending_stats(SYSCTL_HANDLER_ARGS)
{
	struct qat_ocf_softc *sc = device_get_softc((device_t)arg1);
	struct sbuf *sb = sbuf_new_for_sysctl(NULL, NULL, 2048, req);
	uint64_t v[10];
	int error;
	if (sb == NULL)
		return ENOMEM;
	sx_slock(&sc->control_sx);
	for (int i = 0; i < sc->numCyInstances; i++) {
		struct qat_ocf_instance *inst = &sc->cyInstHandles[i];
		mtx_lock(&inst->pending_mtx);
		v[0] = inst->pending_count; v[1] = inst->pending_busy;
		v[2] = inst->pending_admitted; v[3] = inst->pending_submitted;
		v[4] = inst->pending_retries; v[5] = inst->pending_full;
		v[6] = inst->pending_errors; v[7] = inst->pending_highwater;
		v[8] = inst->pending_runs; v[9] = inst->pending_kicks;
		mtx_unlock(&inst->pending_mtx);
		sbuf_printf(sb, "%s%d:pending=%ju,busy=%ju,admitted=%ju,submitted=%ju,retries=%ju,full=%ju,errors=%ju,highwater=%ju,runs=%ju,kicks=%ju",
		    i ? " " : "", i, (uintmax_t)v[0], (uintmax_t)v[1], (uintmax_t)v[2],
		    (uintmax_t)v[3], (uintmax_t)v[4], (uintmax_t)v[5], (uintmax_t)v[6],
		    (uintmax_t)v[7], (uintmax_t)v[8], (uintmax_t)v[9]);
	}
	sx_sunlock(&sc->control_sx);
	error = sbuf_finish(sb);
	sbuf_delete(sb);
	return error;
}
