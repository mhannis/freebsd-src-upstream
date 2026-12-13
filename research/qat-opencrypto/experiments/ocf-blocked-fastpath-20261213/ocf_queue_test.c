/* Diagnostic only. Null-cipher requests; never handles IPsec algorithms. */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/sysctl.h>
#include <sys/taskqueue.h>
#include <machine/atomic.h>
#include <opencrypto/cryptodev.h>
#include "cryptodev_if.h"

#define OLD_REQS 256
#define NEW_REQS 64
MALLOC_DEFINE(M_OCF_QTEST, "ocf_qtest", "OpenCrypto queue test records");

struct test_softc;
struct test_req {
	struct test_softc *sc;
	struct cryptop *crp;
	u_int id;
	unsigned char data[16];
};
struct test_softc {
	device_t dev;
	struct mtx lock;
	struct taskqueue *tq;
	struct task unregister_task;
	struct test_req *requests;
	int hid, hid2, mode, unregister_error;
	u_int second_ready, independent_completed;
	u_int busy, blocked, attempts, completed, errors, migrated;
	u_int accepted, late, old_bypassed, high, active, unregister_done, rescues;
};

static int
test_probe_session(device_t dev, const struct crypto_session_params *csp)
{
	if (csp->csp_mode != CSP_MODE_CIPHER ||
	    csp->csp_cipher_alg != CRYPTO_NULL_CBC ||
	    csp->csp_cipher_klen != 0 || csp->csp_ivlen != 0)
		return (EINVAL);
	return (-1000); /* Less preferred than cryptosoft; explicit HID in tests. */
}

static int test_newsession(device_t dev, crypto_session_t cses,
    const struct crypto_session_params *csp) { return (0); }
static void test_freesession(device_t dev, crypto_session_t cses) { }

static int
test_callback(struct cryptop *crp)
{
	struct test_req *r = crp->crp_opaque;
	struct test_softc *sc = r->sc;
	int i;

	if (crp->crp_etype == EAGAIN) {
		atomic_add_int(&sc->migrated, 1);
		return (crypto_dispatch(crp));
	}
	if (crp->crp_etype != 0)
		atomic_add_int(&sc->errors, 1);
	for (i = 0; i < sizeof(r->data); i++) {
		if (r->data[i] != (unsigned char)(r->id + i)) {
			atomic_add_int(&sc->errors, 1);
			break;
		}
	}
	/* Deliberately release the session and request before process returns. */
	crypto_freesession(crp->crp_session);
	crypto_freereq(crp);
	r->crp = NULL;
	atomic_add_rel_int(&sc->completed, 1);
	return (0);
}

static int
test_process(device_t dev, struct cryptop *crp, int hint)
{
	struct test_softc *sc = device_get_softc(dev);
	struct test_req *r = crp->crp_opaque;

	atomic_add_int(&sc->attempts, 1);
	if (sc->mode == 5 && r->id >= OLD_REQS) {
		if (atomic_load_acq_int(&sc->second_ready) == 0)
			return (ERESTART);
	} else if (atomic_load_acq_int(&sc->blocked) != 0)
		return (ERESTART);
	atomic_add_int(&sc->active, 1);
	/* Keep a backlog visible while fresh async/batch work is submitted. */
	if (sc->mode >= 3 && r->id < OLD_REQS)
		DELAY(50);
	mtx_lock(&sc->lock);
	if (r->id < OLD_REQS && sc->high >= OLD_REQS)
		sc->old_bypassed++;
	if (sc->accepted != 0 && r->id < sc->high)
		sc->late++;
	if (r->id > sc->high)
		sc->high = r->id;
	sc->accepted++;
	mtx_unlock(&sc->lock);
	crp->crp_etype = 0;
	crypto_done(crp);
	atomic_subtract_rel_int(&sc->active, 1);
	return (0);
}

static int
register_test(struct test_softc *sc)
{
	sc->hid = crypto_get_driverid(sc->dev, 0,
	    CRYPTOCAP_F_SOFTWARE | CRYPTOCAP_F_SYNC);
	return (sc->hid < 0 ? ENXIO : 0);
}

static void
unregister_test(void *arg, int pending)
{
	struct test_softc *sc = arg;
	sc->unregister_error = crypto_unregister_all(sc->hid);
	atomic_store_rel_int(&sc->unregister_done, 1);
}

static int
wait_count(u_int *value, u_int wanted, int ticks)
{
	while (ticks-- > 0) {
		if (atomic_load_acq_int(value) >= wanted)
			return (0);
		pause("ocfqtest", 1);
	}
	return (ETIMEDOUT);
}

static int
run_test(struct test_softc *sc, int mode)
{
	struct crypto_session_params csp = {0};
	crypto_session_t cses;
	struct cryptopq batch;
	u_int total, i, j;
	int error, software;

	software = crypto_find_driver("cryptosoft");
	if (software < 0)
		return (ENXIO);
	csp.csp_mode = CSP_MODE_CIPHER;
	csp.csp_cipher_alg = CRYPTO_NULL_CBC;
	/* Verify the migration target before making any queued requests. */
	error = crypto_newsession(&cses, &csp, software);
	if (error != 0)
		return (error);
	crypto_freesession(cses);
	total = mode == 2 ? OLD_REQS : OLD_REQS + NEW_REQS;
	sc->attempts = sc->completed = sc->errors = sc->migrated = 0;
	sc->accepted = sc->late = sc->high = sc->active = 0;
	sc->old_bypassed = 0;
	sc->unregister_done = sc->rescues = 0;
	sc->unregister_error = 0;
	sc->mode = mode;
	sc->second_ready = sc->independent_completed = 0;
	if (mode == 5) {
		sc->hid2 = crypto_get_driverid(sc->dev, 0,
		    CRYPTOCAP_F_SOFTWARE | CRYPTOCAP_F_SYNC);
		if (sc->hid2 < 0)
			return (ENXIO);
	}
	sc->requests = mallocarray(total, sizeof(*sc->requests), M_OCF_QTEST,
	    M_WAITOK | M_ZERO);
	for (i = 0; i < total; i++) {
		struct test_req *r = &sc->requests[i];
		error = crypto_newsession(&cses, &csp,
		    mode == 5 && i >= OLD_REQS ? sc->hid2 : sc->hid);
		if (error != 0)
			goto allocation_failed;
		r->sc = sc;
		r->id = i;
		r->crp = crypto_getreq(cses, M_WAITOK);
		if (r->crp == NULL) {
			crypto_freesession(cses);
			error = ENOMEM;
			goto allocation_failed;
		}
		for (j = 0; j < sizeof(r->data); j++)
			r->data[j] = (unsigned char)(i + j);
		crypto_use_buf(r->crp, r->data, sizeof(r->data));
		r->crp->crp_payload_length = sizeof(r->data);
		r->crp->crp_op = CRYPTO_OP_ENCRYPT;
		r->crp->crp_flags = CRYPTO_F_CBIMM;
		r->crp->crp_callback = test_callback;
		r->crp->crp_opaque = r;
	}
	atomic_store_rel_int(&sc->blocked, 1);
	for (i = 0; i < OLD_REQS; i++)
		crypto_dispatch(sc->requests[i].crp);
	pause("ocfqblock", MAX(1, hz / 20));
	if (mode == 5) {
		for (i = OLD_REQS; i < total; i++)
			crypto_dispatch(sc->requests[i].crp);
		pause("ocfqsecond", MAX(1, hz / 20));
		atomic_store_rel_int(&sc->second_ready, 1);
		crypto_unblock(sc->hid2, CRYPTO_SYMQ);
		error = wait_count(&sc->completed, NEW_REQS, hz);
		sc->independent_completed = atomic_load_acq_int(&sc->completed);
		if (error != 0 || sc->independent_completed != NEW_REQS)
			atomic_add_int(&sc->errors, 1);
		/* Always release the first driver so a failed check can drain. */
		atomic_store_rel_int(&sc->blocked, 0);
		crypto_unblock(sc->hid, CRYPTO_SYMQ);
	} else if (mode != 2) {
		atomic_store_rel_int(&sc->blocked, 0);
		crypto_unblock(sc->hid, CRYPTO_SYMQ);
		TAILQ_INIT(&batch);
		for (i = OLD_REQS; i < total; i++) {
			if (mode == 3)
				crypto_dispatch_async(sc->requests[i].crp, 0);
			else if (mode == 4)
				TAILQ_INSERT_TAIL(&batch, sc->requests[i].crp, crp_next);
			else
				crypto_dispatch(sc->requests[i].crp);
		}
		if (mode == 4)
			crypto_dispatch_batch(&batch, 0);
	} else {
		taskqueue_enqueue(sc->tq, &sc->unregister_task);
		for (i = 0; i < hz; i++) {
			if (crypto_find_driver(device_get_nameunit(sc->dev)) < 0)
				break;
			pause("ocfqremove", 1);
		}
		/* Allow automatic cleanup to wake the queue. Rescue if it does not. */
		if (wait_count(&sc->completed, total, MAX(1, hz / 5)) != 0) {
			sc->rescues++;
			crypto_unblock(software, CRYPTO_SYMQ);
		}
	}
	error = wait_count(&sc->completed, total, 5 * hz);
	if (error != 0)
		return (error); /* Retain records/busy: never free live requests. */
	while (atomic_load_acq_int(&sc->active) != 0)
		pause("ocfqactive", 1);
	if (mode == 2) {
		error = wait_count(&sc->unregister_done, 1, 5 * hz);
		if (error != 0)
			return (error);
		taskqueue_drain(sc->tq, &sc->unregister_task);
		error = register_test(sc);
		if (error != 0)
			return (error);
	}
	if (mode == 5) {
		crypto_unregister_all(sc->hid2);
		sc->hid2 = -1;
	}
	free(sc->requests, M_OCF_QTEST);
	sc->requests = NULL;
	atomic_store_rel_int(&sc->busy, 0);
	return (sc->errors != 0 || sc->unregister_error != 0 ? EIO : 0);

allocation_failed:
	while (i-- > 0) {
		crypto_freesession(sc->requests[i].crp->crp_session);
		crypto_freereq(sc->requests[i].crp);
	}
	free(sc->requests, M_OCF_QTEST);
	sc->requests = NULL;
	if (mode == 5) {
		crypto_unregister_all(sc->hid2);
		sc->hid2 = -1;
	}
	return (error);
}

static int
test_sysctl(SYSCTL_HANDLER_ARGS)
{
	struct test_softc *sc = arg1;
	int mode = sc->mode, error;
	error = sysctl_handle_int(oidp, &mode, 0, req);
	if (error != 0 || req->newptr == NULL)
		return (error);
	if (mode < 1 || mode > 5)
		return (EINVAL);
	if (!atomic_cmpset_int(&sc->busy, 0, 1))
		return (EBUSY);
	error = run_test(sc, mode);
	if (sc->requests == NULL)
		atomic_store_rel_int(&sc->busy, 0);
	return (error);
}

static void
test_identify(driver_t *drv, device_t parent)
{
	if (device_find_child(parent, "ocf_queue_test", DEVICE_UNIT_ANY) == NULL)
		BUS_ADD_CHILD(parent, 0, "ocf_queue_test", 0);
}
static int test_probe(device_t dev) {
	device_set_desc(dev, "Diagnostic null-cipher queue/lifecycle test");
	return (BUS_PROBE_NOWILDCARD);
}
static int
test_attach(device_t dev)
{
	struct test_softc *sc = device_get_softc(dev);
	struct sysctl_ctx_list *ctx = device_get_sysctl_ctx(dev);
	struct sysctl_oid_list *tree = SYSCTL_CHILDREN(device_get_sysctl_tree(dev));
	int error;
	sc->dev = dev;
	sc->hid2 = -1;
	mtx_init(&sc->lock, "ocf qtest", NULL, MTX_DEF);
	TASK_INIT(&sc->unregister_task, 0, unregister_test, sc);
	sc->tq = taskqueue_create("ocf_qtest", M_WAITOK,
	    taskqueue_thread_enqueue, &sc->tq);
	taskqueue_start_threads(&sc->tq, 1, PI_NET, "ocf_qtest");
	error = register_test(sc);
	if (error != 0) {
		taskqueue_free(sc->tq);
		mtx_destroy(&sc->lock);
		return (error);
	}
	SYSCTL_ADD_PROC(ctx, tree, OID_AUTO, "run", CTLTYPE_INT | CTLFLAG_RW |
	    CTLFLAG_MPSAFE, sc, 0, test_sysctl, "I",
	    "1=ordering 2=unregister 3=async admission 4=batch admission 5=mixed-driver progress");
#define COUNTER(n) SYSCTL_ADD_UINT(ctx, tree, OID_AUTO, #n, CTLFLAG_RD, &sc->n, 0, #n)
	COUNTER(busy); COUNTER(attempts); COUNTER(completed); COUNTER(errors);
	COUNTER(migrated); COUNTER(accepted); COUNTER(late); COUNTER(active);
	COUNTER(old_bypassed); COUNTER(independent_completed);
	COUNTER(unregister_done); COUNTER(rescues);
#undef COUNTER
	return (0);
}
static int
test_detach(device_t dev)
{
	struct test_softc *sc = device_get_softc(dev);
	if (atomic_load_acq_int(&sc->busy) != 0)
		return (EBUSY);
	crypto_unregister_all(sc->hid);
	taskqueue_free(sc->tq);
	mtx_destroy(&sc->lock);
	return (0);
}
static device_method_t test_methods[] = {
	DEVMETHOD(device_identify, test_identify),
	DEVMETHOD(device_probe, test_probe),
	DEVMETHOD(device_attach, test_attach),
	DEVMETHOD(device_detach, test_detach),
	DEVMETHOD(cryptodev_probesession, test_probe_session),
	DEVMETHOD(cryptodev_newsession, test_newsession),
	DEVMETHOD(cryptodev_freesession, test_freesession),
	DEVMETHOD(cryptodev_process, test_process),
	DEVMETHOD_END
};
static driver_t test_driver = {
	"ocf_queue_test", test_methods, sizeof(struct test_softc)
};
DRIVER_MODULE(ocf_queue_test, nexus, test_driver, 0, 0);
MODULE_VERSION(ocf_queue_test, 3);
MODULE_DEPEND(ocf_queue_test, crypto, 1, 1, 1);
