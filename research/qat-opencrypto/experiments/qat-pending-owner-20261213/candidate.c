/* SPDX-License-Identifier: BSD-3-Clause */
/* Copyright(c) 2007-2025 Intel Corporation */
/* System headers */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/cpu.h>
#include <sys/kernel.h>
#include <sys/mbuf.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/sysctl.h>
#include <sys/sx.h>
#include <sys/sbuf.h>
#include <sys/taskqueue.h>
#include <sys/proc.h>

/* Cryptodev headers */
#include <opencrypto/cryptodev.h>
#include "cryptodev_if.h"

/* QAT specific headers */
#include "cpa.h"
#include "cpa_cy_im.h"
#include "cpa_cy_sym_dp.h"
#include "adf_accel_devices.h"
#include "adf_common_drv.h"
#include "lac_sym_hash_defs.h"
#include "lac_sym_qat_hash_defs_lookup.h"

/* To get only IRQ instances */
#include "icp_accel_devices.h"
#include "icp_adf_accel_mgr.h"
#include "lac_sal_types.h"

/* To disable AEAD HW MAC verification */
#include "icp_sal_user.h"

/* QAT OCF specific headers */
#include "qat_ocf_mem_pool.h"
#include "qat_ocf_utils.h"

#define QAT_OCF_MAX_INSTANCES (256)
#define QAT_OCF_SESSION_WAIT_TIMEOUT_MS (1000)

/* Isolated A/B diagnostic: keep all correctness fixes, select retry path. */
static int qat_native_backpressure = 0;
SYSCTL_INT(_hw, OID_AUTO, qat_native_backpressure, CTLFLAG_RWTUN,
    &qat_native_backpressure, 0, "QAT native OpenCrypto backpressure");

static u_long qat_retry_cookie;
SYSCTL_ULONG(_hw, OID_AUTO, qat_retry_cookie, CTLFLAG_RD,
    &qat_retry_cookie, 0, "QAT cookie resource retries");
static u_long qat_retry_session;
SYSCTL_ULONG(_hw, OID_AUTO, qat_retry_session, CTLFLAG_RD,
    &qat_retry_session, 0, "QAT session resource retries");
static u_long qat_retry_enqueue;
SYSCTL_ULONG(_hw, OID_AUTO, qat_retry_enqueue, CTLFLAG_RD,
    &qat_retry_enqueue, 0, "QAT enqueue resource retries");

/* Diagnostic selector for a matched native-backpressure comparison. */
static u_int qat_retry_wakeup_fix = 1;
SYSCTL_UINT(_hw, OID_AUTO, qat_retry_wakeup_fix, CTLFLAG_RWTUN,
    &qat_retry_wakeup_fix, 0, "Preserve new retry markers and earliest wake deadline");
static u_long qat_retry_timer_arms, qat_retry_timer_wakes;
SYSCTL_ULONG(_hw, OID_AUTO, qat_retry_timer_arms, CTLFLAG_RD,
    &qat_retry_timer_arms, 0, "Fallback timer requests");
SYSCTL_ULONG(_hw, OID_AUTO, qat_retry_timer_wakes, CTLFLAG_RD,
    &qat_retry_timer_wakes, 0, "Fallback timer executions");

/* Select new sessions only; existing sessions keep their hardware context. */
static u_int qat_balance_sessions;
SYSCTL_UINT(_hw, OID_AUTO, qat_balance_sessions, CTLFLAG_RWTUN,
    &qat_balance_sessions, 0, "Use least-session QAT instance instead of creator CPU");

/* Diagnostic control: consume one published retry notification per wake. */
static u_int qat_retry_coalesce;
SYSCTL_UINT(_hw, OID_AUTO, qat_retry_coalesce, CTLFLAG_RWTUN,
    &qat_retry_coalesce, 0, "Consume native retry marker before completion wake");
static u_long qat_retry_callback_wakes;
SYSCTL_ULONG(_hw, OID_AUTO, qat_retry_callback_wakes, CTLFLAG_RD,
    &qat_retry_callback_wakes, 0, "Native retry completion wake notifications");

/* Experimental driver-only admission; compare with native backpressure off. */
static u_int qat_pending_enable;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_enable, CTLFLAG_RWTUN,
    &qat_pending_enable, 0, "Retain resource-limited requests inside QAT");
static u_int qat_pending_limit = QAT_PENDING_MAX;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_limit, CTLFLAG_RW,
    &qat_pending_limit, 0, "Pending cap per instance, clamped to 1..1024");
/* Zero is the first candidate's behavior; nonzero gates wakeups on credits. */
static u_int qat_pending_minfree;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_minfree, CTLFLAG_RW,
    &qat_pending_minfree, 0, "Minimum available ring slots before worker wake, max 64");
/* Immutable while loaded: every submission and retirement uses one owner.
 * This removes only the redundant API mutex, not producer/DMA synchronization. */
static u_int qat_owner_nolock;
SYSCTL_UINT(_hw, OID_AUTO, qat_owner_nolock, CTLFLAG_RDTUN,
    &qat_owner_nolock, 0, "Exclusive owner mode; immutable until module reload");
static u_int qat_pending_inline;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_inline, CTLFLAG_RW,
    &qat_pending_inline, 0, "Extra requests drained by direct owner, max 64");
static u_int qat_pending_force;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_force, CTLFLAG_RW,
    &qat_pending_force, 0, "Diagnostic: send idle admissions through worker");
static u_int qat_pending_inject_retries;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_inject_retries, CTLFLAG_RW,
    &qat_pending_inject_retries, 0, "Diagnostic: finite pre-allocation resource failures");
static u_int qat_pending_inject_enqueue;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_inject_enqueue, CTLFLAG_RW,
    &qat_pending_inject_enqueue, 0, "Diagnostic: finite prepared-head resource failures");
static u_int qat_pending_inject_error;
SYSCTL_UINT(_hw, OID_AUTO, qat_pending_inject_error, CTLFLAG_RW,
    &qat_pending_inject_error, 0, "Diagnostic: finite prepared-head terminal errors");

MALLOC_DEFINE(M_QAT_OCF, "qat_ocf", "qat_ocf(4) memory allocations");

/* QAT OCF internal structures */
struct qat_ocf_retired {
	STAILQ_ENTRY(qat_ocf_retired) link;
	struct qat_ocf_instance *instance;
	struct qat_ocf_session enc;
	struct qat_ocf_session dec;
};
STAILQ_HEAD(qat_ocf_retired_list, qat_ocf_retired);

struct qat_ocf_softc {
	device_t sc_dev;
	struct sysctl_oid *rc;
	uint32_t enabled;
	int32_t cryptodev_id;
	struct qat_ocf_instance cyInstHandles[QAT_OCF_MAX_INSTANCES];
	int32_t numCyInstances;
	struct mtx state_mtx;
	struct sx control_sx;
	u_int active_sessions;
	u_int instance_sessions[QAT_OCF_MAX_INSTANCES];
	u_int next_instance;
	bool accepting_sessions;
	struct qat_ocf_retired_list retired;
	struct timeout_task reclaim_task;
	struct timeout_task unblock_task;
	volatile u_int retry_pending;
	u_int deferred_sessions;
	u_int reclaimed_sessions;
};

/* Function definitions */
static void qat_ocf_freesession(device_t dev, crypto_session_t cses);
static int qat_ocf_probesession(device_t dev,
				const struct crypto_session_params *csp);
static int qat_ocf_newsession(device_t dev,
			      crypto_session_t cses,
			      const struct crypto_session_params *csp);
static int qat_ocf_attach(device_t dev);
static int qat_ocf_detach(device_t dev);
static void qat_pending_worker(void *, int);
static void qat_pending_kick_locked(struct qat_ocf_instance *);

static bool
qat_pending_fault(u_int *value)
{

	u_int n;
	while ((n = atomic_load_int(value)) != 0)
		if (atomic_cmpset_int(value, n, n - 1))
			return true;
	return false;
}


static void
qat_ocf_unblock(void *arg, int pending)
{
	struct qat_ocf_softc *sc = arg;
	u_int fixed = atomic_load_int(&qat_retry_wakeup_fix);

	atomic_add_long(&qat_retry_timer_wakes, 1);
	/* Consume this notification before publishing the wakeup. A new retry
	 * can publish retry_pending after crypto_unblock() makes work runnable;
	 * the old notification must not erase that newer request.
	 */
	if (fixed)
		atomic_store_int(&sc->retry_pending, 0);
	if (sc->cryptodev_id >= 0)
		crypto_unblock(sc->cryptodev_id, CRYPTO_SYMQ);
	if (!fixed)
		atomic_store_int(&sc->retry_pending, 0);
}

static void
qat_ocf_retry_later(struct qat_ocf_softc *sc)
{
	atomic_store_int(&sc->retry_pending, 1);
	/* A completion can race with opencrypto marking the queue blocked.
	 * This delayed wakeup covers that race and a retry with no completion. */
	atomic_add_long(&qat_retry_timer_arms, 1);
	/* Negative ticks retain an already armed deadline. New retry attempts
	 * must not indefinitely push the only fallback wakeup into the future.
	 */
	taskqueue_enqueue_timeout(taskqueue_thread, &sc->unblock_task,
	    atomic_load_int(&qat_retry_wakeup_fix) ? -1 : 1);
}

static void
symDpCallback(CpaCySymDpOpData *pOpData,
	      CpaStatus result,
	      CpaBoolean verifyResult)
{
	struct qat_ocf_cookie *qat_cookie;
	struct cryptop *crp;
	struct qat_ocf_dsession *qat_dsession = NULL;
	struct qat_ocf_session *qat_session = NULL;
	struct qat_ocf_instance *qat_instance = NULL;
	CpaStatus status;
	int rc = 0;

	qat_cookie = (struct qat_ocf_cookie *)pOpData->pCallbackTag;
	if (!qat_cookie)
		return;

	crp = qat_cookie->crp_op;

	qat_dsession = crypto_get_driver_session(crp->crp_session);
	qat_instance = qat_dsession->qatInstance;

	status = qat_ocf_cookie_dma_post_sync(crp, pOpData);
	if (CPA_STATUS_SUCCESS != status) {
		rc = EIO;
		goto exit;
	}

	status = qat_ocf_cookie_dma_unload(crp, pOpData);
	if (CPA_STATUS_SUCCESS != status) {
		rc = EIO;
		goto exit;
	}

	/* Verify result */
	if (CPA_STATUS_SUCCESS != result) {
		rc = EBADMSG;
		goto exit;
	}

	/* Verify digest by FW (GCM and CCM only) */
	if (CPA_TRUE != verifyResult) {
		rc = EBADMSG;
		goto exit;
	}

	if (CRYPTO_OP_IS_ENCRYPT(crp->crp_op))
		qat_session = &qat_dsession->encSession;
	else
		qat_session = &qat_dsession->decSession;

	/* Copy back digest result if it's stored in separated buffer */
	if (pOpData->digestResult && qat_session->authLen > 0) {
		if ((crp->crp_op & CRYPTO_OP_VERIFY_DIGEST) != 0) {
			char icv[QAT_OCF_MAX_DIGEST] = { 0 };
			crypto_copydata(crp,
					crp->crp_digest_start,
					qat_session->authLen,
					icv);
			if (timingsafe_bcmp(icv,
					    qat_cookie->qat_ocf_digest,
					    qat_session->authLen) != 0) {
				rc = EBADMSG;
				goto exit;
			}
		} else {
			crypto_copyback(crp,
					crp->crp_digest_start,
					qat_session->authLen,
					qat_cookie->qat_ocf_digest);
		}
	}

exit:
	qat_ocf_cookie_free(qat_instance, qat_cookie);
	/* Publish recovery before crypto_done can release the last session. */
	mtx_lock(&qat_instance->pending_mtx);
	qat_instance->pending_generation++;
	qat_pending_kick_locked(qat_instance);
	mtx_unlock(&qat_instance->pending_mtx);
	if (qat_instance->softc->cryptodev_id >= 0 &&
	    atomic_load_int(&qat_instance->softc->retry_pending) != 0 &&
	    (atomic_load_int(&qat_retry_coalesce) == 0 ||
	    atomic_cmpset_int(&qat_instance->softc->retry_pending, 1, 0))) {
		/* A retry published after this consume remains visible. The
		 * separately armed timeout also covers the no-completion case. */
		atomic_add_long(&qat_retry_callback_wakes, 1);
		crypto_unblock(qat_instance->softc->cryptodev_id, CRYPTO_SYMQ);
	}
	crp->crp_etype = rc;
	crypto_done(crp);

	return;
}

static inline CpaPhysicalAddr
qatVirtToPhys(void *virtAddr)
{
	return (CpaPhysicalAddr)vtophys(virtAddr);
}

static int
qat_ocf_probesession(device_t dev, const struct crypto_session_params *csp)
{
	if ((csp->csp_flags & ~(CSP_F_SEPARATE_OUTPUT | CSP_F_SEPARATE_AAD)) !=
	    0) {
		return EINVAL;
	}

	switch (csp->csp_mode) {
	case CSP_MODE_CIPHER:
		switch (csp->csp_cipher_alg) {
		case CRYPTO_AES_CBC:
		case CRYPTO_AES_ICM:
			if (csp->csp_ivlen != AES_BLOCK_LEN)
				return EINVAL;
			break;
		case CRYPTO_AES_XTS:
			if (csp->csp_ivlen != AES_XTS_IV_LEN)
				return EINVAL;
			break;
		default:
			return EINVAL;
		}
		break;
	case CSP_MODE_DIGEST:
		switch (csp->csp_auth_alg) {
		case CRYPTO_SHA1:
		case CRYPTO_SHA1_HMAC:
		case CRYPTO_SHA2_256:
		case CRYPTO_SHA2_256_HMAC:
		case CRYPTO_SHA2_384:
		case CRYPTO_SHA2_384_HMAC:
		case CRYPTO_SHA2_512:
		case CRYPTO_SHA2_512_HMAC:
			break;
		case CRYPTO_AES_NIST_GMAC:
			if (csp->csp_ivlen != AES_GCM_IV_LEN)
				return EINVAL;
			break;
		default:
			return EINVAL;
		}
		break;
	case CSP_MODE_AEAD:
		switch (csp->csp_cipher_alg) {
		case CRYPTO_AES_NIST_GCM_16:
			if (csp->csp_ivlen != AES_GCM_IV_LEN)
				return EINVAL;
			break;
		default:
			return EINVAL;
		}
		break;
	case CSP_MODE_ETA:
		switch (csp->csp_auth_alg) {
		case CRYPTO_SHA1_HMAC:
		case CRYPTO_SHA2_256_HMAC:
		case CRYPTO_SHA2_384_HMAC:
		case CRYPTO_SHA2_512_HMAC:
			switch (csp->csp_cipher_alg) {
			case CRYPTO_AES_CBC:
			case CRYPTO_AES_ICM:
				if (csp->csp_ivlen != AES_BLOCK_LEN)
					return EINVAL;
				break;
			case CRYPTO_AES_XTS:
				if (csp->csp_ivlen != AES_XTS_IV_LEN)
					return EINVAL;
				break;
			default:
				return EINVAL;
			}
			break;
		default:
			return EINVAL;
		}
		break;
	default:
		return EINVAL;
	}

	return CRYPTODEV_PROBE_HARDWARE;
}

static CpaStatus
qat_ocf_session_init(device_t dev,
		     struct cryptop *crp,
		     struct qat_ocf_instance *qat_instance,
		     struct qat_ocf_session *qat_ssession)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	/* Crytpodev structures */
	crypto_session_t cses;
	const struct crypto_session_params *csp;
	/* DP API Session configuration */
	CpaCySymSessionSetupData sessionSetupData = { 0 };
	CpaCySymSessionCtx sessionCtx = NULL;
	Cpa32U sessionCtxSize = 0;

	cses = crp->crp_session;
	if (NULL == cses) {
		device_printf(dev, "no crypto session in cryptodev request\n");
		return CPA_STATUS_FAIL;
	}

	csp = crypto_get_params(cses);
	if (NULL == csp) {
		device_printf(dev, "no session in cryptodev session\n");
		return CPA_STATUS_FAIL;
	}

	/* Common fields */
	sessionSetupData.sessionPriority = CPA_CY_PRIORITY_HIGH;
	/* Cipher key */
	if (crp->crp_cipher_key)
		sessionSetupData.cipherSetupData.pCipherKey =
		    crp->crp_cipher_key;
	else
		sessionSetupData.cipherSetupData.pCipherKey =
		    csp->csp_cipher_key;
	sessionSetupData.cipherSetupData.cipherKeyLenInBytes =
	    csp->csp_cipher_klen;

	/* Auth key */
	if (crp->crp_auth_key)
		sessionSetupData.hashSetupData.authModeSetupData.authKey =
		    crp->crp_auth_key;
	else
		sessionSetupData.hashSetupData.authModeSetupData.authKey =
		    csp->csp_auth_key;
	sessionSetupData.hashSetupData.authModeSetupData.authKeyLenInBytes =
	    csp->csp_auth_klen;

	qat_ssession->aadLen = crp->crp_aad_length;
	if (CPA_TRUE == is_sep_aad_supported(csp))
		sessionSetupData.hashSetupData.authModeSetupData.aadLenInBytes =
		    crp->crp_aad_length;
	else
		sessionSetupData.hashSetupData.authModeSetupData.aadLenInBytes =
		    0;

	/* Just setup algorithm - regardless of mode */
	if (csp->csp_cipher_alg) {
		sessionSetupData.symOperation = CPA_CY_SYM_OP_CIPHER;

		switch (csp->csp_cipher_alg) {
		case CRYPTO_AES_CBC:
			sessionSetupData.cipherSetupData.cipherAlgorithm =
			    CPA_CY_SYM_CIPHER_AES_CBC;
			break;
		case CRYPTO_AES_ICM:
			sessionSetupData.cipherSetupData.cipherAlgorithm =
			    CPA_CY_SYM_CIPHER_AES_CTR;
			break;
		case CRYPTO_AES_XTS:
			sessionSetupData.cipherSetupData.cipherAlgorithm =
			    CPA_CY_SYM_CIPHER_AES_XTS;
			break;
		case CRYPTO_AES_NIST_GCM_16:
			sessionSetupData.cipherSetupData.cipherAlgorithm =
			    CPA_CY_SYM_CIPHER_AES_GCM;
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_AES_GCM;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			break;
		default:
			device_printf(dev,
				      "cipher_alg: %d not supported\n",
				      csp->csp_cipher_alg);
			status = CPA_STATUS_UNSUPPORTED;
			goto fail;
		}
	}

	if (csp->csp_auth_alg) {
		switch (csp->csp_auth_alg) {
		case CRYPTO_SHA1_HMAC:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA1;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			break;
		case CRYPTO_SHA1:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA1;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_PLAIN;
			break;

		case CRYPTO_SHA2_256_HMAC:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA256;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			break;
		case CRYPTO_SHA2_256:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA256;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_PLAIN;
			break;

		case CRYPTO_SHA2_224_HMAC:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA224;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			break;
		case CRYPTO_SHA2_224:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA224;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_PLAIN;
			break;

		case CRYPTO_SHA2_384_HMAC:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA384;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			break;
		case CRYPTO_SHA2_384:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA384;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_PLAIN;
			break;

		case CRYPTO_SHA2_512_HMAC:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA512;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			break;
		case CRYPTO_SHA2_512:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_SHA512;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_PLAIN;
			break;
		case CRYPTO_AES_NIST_GMAC:
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_AES_GMAC;
			break;
		default:
			status = CPA_STATUS_UNSUPPORTED;
			goto fail;
		}
	} /* csp->csp_auth_alg */

	/* Setting digest-length if no cipher-only mode is set */
	if (csp->csp_mode != CSP_MODE_CIPHER) {
		lac_sym_qat_hash_defs_t *pHashDefsInfo = NULL;
		if (csp->csp_auth_mlen) {
			sessionSetupData.hashSetupData.digestResultLenInBytes =
			    csp->csp_auth_mlen;
			qat_ssession->authLen = csp->csp_auth_mlen;
		} else {
			LacSymQat_HashDefsLookupGet(
			    qat_instance->cyInstHandle,
			    sessionSetupData.hashSetupData.hashAlgorithm,
			    &pHashDefsInfo);
			if (NULL == pHashDefsInfo) {
				device_printf(
				    dev,
				    "unable to find corresponding hash data\n");
				status = CPA_STATUS_UNSUPPORTED;
				goto fail;
			}
			sessionSetupData.hashSetupData.digestResultLenInBytes =
			    pHashDefsInfo->algInfo->digestLength;
			qat_ssession->authLen =
			    pHashDefsInfo->algInfo->digestLength;
		}
		sessionSetupData.verifyDigest = CPA_FALSE;
	}

	switch (csp->csp_mode) {
	case CSP_MODE_AEAD:
	case CSP_MODE_ETA:
		sessionSetupData.symOperation =
		    CPA_CY_SYM_OP_ALGORITHM_CHAINING;
		/* Place the digest result in a buffer unrelated to srcBuffer */
		sessionSetupData.digestIsAppended = CPA_FALSE;
		/* Due to FW limitation to verify only appended MACs */
		sessionSetupData.verifyDigest = CPA_FALSE;
		if (CRYPTO_OP_IS_ENCRYPT(crp->crp_op)) {
			sessionSetupData.cipherSetupData.cipherDirection =
			    CPA_CY_SYM_CIPHER_DIRECTION_ENCRYPT;
			sessionSetupData.algChainOrder =
			    CPA_CY_SYM_ALG_CHAIN_ORDER_CIPHER_THEN_HASH;
		} else {
			sessionSetupData.cipherSetupData.cipherDirection =
			    CPA_CY_SYM_CIPHER_DIRECTION_DECRYPT;
			sessionSetupData.algChainOrder =
			    CPA_CY_SYM_ALG_CHAIN_ORDER_HASH_THEN_CIPHER;
		}
		break;
	case CSP_MODE_CIPHER:
		if (CRYPTO_OP_IS_ENCRYPT(crp->crp_op)) {
			sessionSetupData.cipherSetupData.cipherDirection =
			    CPA_CY_SYM_CIPHER_DIRECTION_ENCRYPT;
		} else {
			sessionSetupData.cipherSetupData.cipherDirection =
			    CPA_CY_SYM_CIPHER_DIRECTION_DECRYPT;
		}
		sessionSetupData.symOperation = CPA_CY_SYM_OP_CIPHER;
		break;
	case CSP_MODE_DIGEST:
		sessionSetupData.symOperation = CPA_CY_SYM_OP_HASH;
		if (csp->csp_auth_alg == CRYPTO_AES_NIST_GMAC) {
			sessionSetupData.symOperation =
			    CPA_CY_SYM_OP_ALGORITHM_CHAINING;
			/* GMAC is always encrypt */
			sessionSetupData.cipherSetupData.cipherDirection =
			    CPA_CY_SYM_CIPHER_DIRECTION_ENCRYPT;
			sessionSetupData.algChainOrder =
			    CPA_CY_SYM_ALG_CHAIN_ORDER_CIPHER_THEN_HASH;
			sessionSetupData.cipherSetupData.cipherAlgorithm =
			    CPA_CY_SYM_CIPHER_AES_GCM;
			sessionSetupData.hashSetupData.hashAlgorithm =
			    CPA_CY_SYM_HASH_AES_GMAC;
			sessionSetupData.hashSetupData.hashMode =
			    CPA_CY_SYM_HASH_MODE_AUTH;
			/* Same key for cipher and auth */
			sessionSetupData.cipherSetupData.pCipherKey =
			    csp->csp_auth_key;
			sessionSetupData.cipherSetupData.cipherKeyLenInBytes =
			    csp->csp_auth_klen;
			/* Generated GMAC stored in separated buffer */
			sessionSetupData.digestIsAppended = CPA_FALSE;
			/* Digest verification not allowed in GMAC case */
			sessionSetupData.verifyDigest = CPA_FALSE;
			/* No AAD allowed */
			sessionSetupData.hashSetupData.authModeSetupData
			    .aadLenInBytes = 0;
		} else {
			sessionSetupData.cipherSetupData.cipherDirection =
			    CPA_CY_SYM_CIPHER_DIRECTION_ENCRYPT;
			sessionSetupData.symOperation = CPA_CY_SYM_OP_HASH;
			sessionSetupData.digestIsAppended = CPA_FALSE;
		}
		break;
	default:
		device_printf(dev,
			      "%s: unhandled crypto algorithm %d, %d\n",
			      __func__,
			      csp->csp_cipher_alg,
			      csp->csp_auth_alg);
		status = CPA_STATUS_FAIL;
		goto fail;
	}

	/* Extracting session size */
	status = cpaCySymSessionCtxGetSize(qat_instance->cyInstHandle,
					   &sessionSetupData,
					   &sessionCtxSize);
	if (CPA_STATUS_SUCCESS != status) {
		device_printf(dev, "unable to get session size\n");
		goto fail;
	}

	/* Allocating contiguous memory for session */
	sessionCtx = contigmalloc(sessionCtxSize,
				  M_QAT_OCF,
				  M_NOWAIT,
				  0,
				  ~1UL,
				  1 << (ilog2(sessionCtxSize - 1) + 1),
				  0);
	if (NULL == sessionCtx) {
		device_printf(dev, "unable to allocate memory for session\n");
		status = CPA_STATUS_RESOURCE;
		goto fail;
	}

	status = cpaCySymDpInitSession(qat_instance->cyInstHandle,
				       &sessionSetupData,
				       sessionCtx);
	if (CPA_STATUS_SUCCESS != status) {
		device_printf(dev, "session initialization failed\n");
		goto fail;
	}

	/* NOTE: lets keep double session (both directions) approach to overcome
	 * lack of direction update in FBSD QAT.
	 */
	qat_ssession->sessionCtx = sessionCtx;
	qat_ssession->sessionCtxSize = sessionCtxSize;

	return CPA_STATUS_SUCCESS;

fail:
	/* Release resources if any */
	if (sessionCtx)
		free(sessionCtx, M_QAT_OCF);

	return status;
}

static int
qat_ocf_newsession(device_t dev,
		   crypto_session_t cses,
		   const struct crypto_session_params *csp)
{
	/* Cryptodev QAT structures */
	struct qat_ocf_softc *qat_softc;
	struct qat_ocf_dsession *qat_dsession;
	struct qat_ocf_instance *qat_instance;
	u_int cpu_id = PCPU_GET(cpuid);
	u_int selected, candidate, n;

	/* Create cryptodev session */
	qat_softc = device_get_softc(dev);
	mtx_lock(&qat_softc->state_mtx);
	if (qat_softc->accepting_sessions && qat_softc->numCyInstances > 0) {
		selected = cpu_id % qat_softc->numCyInstances;
		if (atomic_load_int(&qat_balance_sessions) != 0) {
			selected = qat_softc->next_instance % qat_softc->numCyInstances;
			for (n = 1; n < qat_softc->numCyInstances; n++) {
				candidate = (qat_softc->next_instance + n) %
				    qat_softc->numCyInstances;
				if (qat_softc->instance_sessions[candidate] <
				    qat_softc->instance_sessions[selected])
					selected = candidate;
			}
		}
		qat_instance = &qat_softc->cyInstHandles[selected];
		qat_dsession = crypto_get_driver_session(cses);
		if (NULL == qat_dsession) {
			device_printf(dev, "Unable to create new session\n");
			mtx_unlock(&qat_softc->state_mtx);
			return (EINVAL);
		}

		/* Add only instance at this point remaining operations moved to
		 * lazy session init */
		qat_dsession->retired = malloc(sizeof(struct qat_ocf_retired),
		    M_QAT_OCF, M_NOWAIT | M_ZERO);
		if (qat_dsession->retired == NULL) {
			mtx_unlock(&qat_softc->state_mtx);
			return ENOMEM;
		}
		qat_dsession->qatInstance = qat_instance;
		qat_softc->active_sessions++;
		qat_softc->instance_sessions[selected]++;
		qat_softc->next_instance = (selected + 1) % qat_softc->numCyInstances;
	} else {
		mtx_unlock(&qat_softc->state_mtx);
		return ENXIO;
	}
	mtx_unlock(&qat_softc->state_mtx);

	return 0;
}

static CpaStatus
qat_ocf_remove_session(device_t dev,
		       CpaInstanceHandle cyInstHandle,
		       struct qat_ocf_session *qat_session)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	CpaBoolean in_use;

	if (NULL == qat_session->sessionCtx)
		return CPA_STATUS_SUCCESS;

	/* The Intel callback count drops after symDpCallback returns.  Never
	 * wait here: freesession may itself run from that completion callback. */
	status = cpaCySymSessionInUse(qat_session->sessionCtx, &in_use);
	if (status != CPA_STATUS_SUCCESS)
		return status;
	if (in_use)
		return CPA_STATUS_RETRY;

	status = cpaCySymDpRemoveSession(cyInstHandle, qat_session->sessionCtx);
	if (CPA_STATUS_SUCCESS != status)
		return status;

	explicit_bzero(qat_session->sessionCtx, qat_session->sessionCtxSize);
	free(qat_session->sessionCtx, M_QAT_OCF);
	qat_session->sessionCtx = NULL;
	qat_session->sessionCtxSize = 0;

	return CPA_STATUS_SUCCESS;
}

static void qat_pending_kick_locked(struct qat_ocf_instance *);

static bool
qat_ocf_reclaim_one(struct qat_ocf_softc *sc, struct qat_ocf_retired *r)
{
	struct qat_ocf_instance *instance = r->instance;
	bool done;

	if (qat_owner_nolock) {
		/* A completion may retire a session while its submitter is still
		 * returning. Never wait or recurse into the same API owner. */
		mtx_lock(&instance->pending_mtx);
		if (instance->pending_busy || instance->pending_running) {
			instance->pending_reclaim_waiting = true;
			taskqueue_enqueue_timeout(taskqueue_thread,
			    &sc->reclaim_task, -1);
			mtx_unlock(&instance->pending_mtx);
			return false;
		}
		instance->pending_busy = true;
		mtx_unlock(&instance->pending_mtx);
	} else {
		mtx_lock(&instance->cyInstMtx);
	}
	qat_ocf_remove_session(sc->sc_dev, instance->cyInstHandle, &r->enc);
	qat_ocf_remove_session(sc->sc_dev, instance->cyInstHandle, &r->dec);
	done = r->enc.sessionCtx == NULL && r->dec.sessionCtx == NULL;
	if (qat_owner_nolock) {
		mtx_lock(&instance->pending_mtx);
		instance->pending_busy = false;
		instance->pending_reclaim_waiting = false;
		qat_pending_kick_locked(instance);
		mtx_unlock(&instance->pending_mtx);
	} else {
		mtx_unlock(&instance->cyInstMtx);
	}
	return done;
}

/* Count a retiring session until both hardware contexts are gone. */
static void
qat_ocf_session_release(struct qat_ocf_softc *sc, struct qat_ocf_retired *r)
{
	u_int index = r->instance - sc->cyInstHandles;

	mtx_assert(&sc->state_mtx, MA_OWNED);
	KASSERT(index < sc->numCyInstances, ("QAT instance index"));
	KASSERT(sc->instance_sessions[index] > 0 && sc->active_sessions > 0,
	    ("QAT session count underflow"));
	sc->instance_sessions[index]--;
	sc->active_sessions--;
}

static void
qat_ocf_reclaim(void *arg, int pending)
{
	struct qat_ocf_softc *sc = arg;
	struct qat_ocf_retired_list work;
	struct qat_ocf_retired *r;
	bool retry;

	STAILQ_INIT(&work);
	mtx_lock(&sc->state_mtx);
	STAILQ_CONCAT(&work, &sc->retired);
	mtx_unlock(&sc->state_mtx);
	while ((r = STAILQ_FIRST(&work)) != NULL) {
		STAILQ_REMOVE_HEAD(&work, link);
		if (qat_ocf_reclaim_one(sc, r)) {
			mtx_lock(&sc->state_mtx);
			qat_ocf_session_release(sc, r);
			sc->deferred_sessions--;
			sc->reclaimed_sessions++;
			mtx_unlock(&sc->state_mtx);
			free(r, M_QAT_OCF);
		} else {
			mtx_lock(&sc->state_mtx);
			STAILQ_INSERT_TAIL(&sc->retired, r, link);
			mtx_unlock(&sc->state_mtx);
		}
	}
	mtx_lock(&sc->state_mtx);
	retry = !STAILQ_EMPTY(&sc->retired);
	mtx_unlock(&sc->state_mtx);
	if (retry)
		taskqueue_enqueue_timeout(taskqueue_thread, &sc->reclaim_task,
		    MAX(1, hz / 10));
}

static void
qat_ocf_freesession(device_t dev, crypto_session_t cses)
{
	struct qat_ocf_softc *sc = device_get_softc(dev);
	struct qat_ocf_dsession *ds = crypto_get_driver_session(cses);
	struct qat_ocf_retired *r = ds->retired;

	/* Preserve ownership before OpenCrypto releases its session storage. */
	r->instance = ds->qatInstance;
	r->enc = ds->encSession;
	r->dec = ds->decSession;
	if (qat_ocf_reclaim_one(sc, r)) {
		mtx_lock(&sc->state_mtx);
		qat_ocf_session_release(sc, r);
		mtx_unlock(&sc->state_mtx);
		free(r, M_QAT_OCF);
	} else {
		mtx_lock(&sc->state_mtx);
		STAILQ_INSERT_TAIL(&sc->retired, r, link);
		sc->deferred_sessions++;
		mtx_unlock(&sc->state_mtx);
		taskqueue_enqueue_timeout(taskqueue_thread, &sc->reclaim_task, 1);
	}
}

/* QAT GCM/CCM FW API are only algorithms which support separated AAD. */
static CpaStatus
qat_ocf_load_aad_gcm(struct cryptop *crp, struct qat_ocf_cookie *qat_cookie)
{
	CpaCySymDpOpData *pOpData;

	pOpData = &qat_cookie->pOpdata;

	if (NULL != crp->crp_aad)
		memcpy(qat_cookie->qat_ocf_gcm_aad,
		       crp->crp_aad,
		       crp->crp_aad_length);
	else
		crypto_copydata(crp,
				crp->crp_aad_start,
				crp->crp_aad_length,
				qat_cookie->qat_ocf_gcm_aad);

	pOpData->pAdditionalAuthData = qat_cookie->qat_ocf_gcm_aad;
	pOpData->additionalAuthData = qat_cookie->qat_ocf_gcm_aad_paddr;

	return CPA_STATUS_SUCCESS;
}

static CpaStatus
qat_ocf_load_aad(struct cryptop *crp, struct qat_ocf_cookie *qat_cookie)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	const struct crypto_session_params *csp;
	CpaCySymDpOpData *pOpData;
	struct qat_ocf_load_cb_arg args;

	pOpData = &qat_cookie->pOpdata;
	pOpData->pAdditionalAuthData = NULL;
	pOpData->additionalAuthData = 0UL;

	if (crp->crp_aad_length == 0)
		return CPA_STATUS_SUCCESS;

	if (crp->crp_aad_length > ICP_QAT_FW_CCM_GCM_AAD_SZ_MAX)
		return CPA_STATUS_FAIL;

	csp = crypto_get_params(crp->crp_session);

	/* Handle GCM/CCM case */
	if (CPA_TRUE == is_sep_aad_supported(csp))
		return qat_ocf_load_aad_gcm(crp, qat_cookie);

	if (NULL == crp->crp_aad) {
		/* AAD already embedded in source buffer */
		pOpData->messageLenToCipherInBytes = crp->crp_payload_length;
		pOpData->cryptoStartSrcOffsetInBytes = crp->crp_payload_start;

		pOpData->messageLenToHashInBytes =
		    crp->crp_aad_length + crp->crp_payload_length;
		pOpData->hashStartSrcOffsetInBytes = crp->crp_aad_start;

		return CPA_STATUS_SUCCESS;
	}

	/* Separated AAD not supported by QAT - lets place the content
	 * of ADD buffer at the very beginning of source SGL */
	args.crp_op = crp;
	args.qat_cookie = qat_cookie;
	args.pOpData = pOpData;
	args.error = EIO;
	args.mapped = false;
	status = bus_dmamap_load(qat_cookie->gcm_aad_dma_mem.dma_tag,
				 qat_cookie->gcm_aad_dma_mem.dma_map,
				 crp->crp_aad,
				 crp->crp_aad_length,
				 qat_ocf_crypto_load_aadbuf_cb,
				 &args,
				 BUS_DMA_NOWAIT);
	if (status == 0 && args.mapped)
		qat_cookie->is_sep_aad_used = CPA_TRUE;
	if (status == 0)
		status = args.error;

	/* Right after this step we have AAD placed in the first flat buffer
	 * in source SGL */
	pOpData->messageLenToCipherInBytes = crp->crp_payload_length;
	pOpData->cryptoStartSrcOffsetInBytes =
	    crp->crp_aad_length + crp->crp_aad_start + crp->crp_payload_start;

	pOpData->messageLenToHashInBytes =
	    crp->crp_aad_length + crp->crp_payload_length;
	pOpData->hashStartSrcOffsetInBytes = crp->crp_aad_start;

	return status;
}

static CpaStatus
qat_ocf_load(struct cryptop *crp, struct qat_ocf_cookie *qat_cookie)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	CpaCySymDpOpData *pOpData;
	struct qat_ocf_load_cb_arg args;
	/* cryptodev internals */
	const struct crypto_session_params *csp;

	pOpData = &qat_cookie->pOpdata;

	csp = crypto_get_params(crp->crp_session);

	/* Load IV buffer if present */
	if (csp->csp_ivlen > 0) {
		memset(qat_cookie->qat_ocf_iv_buf,
		       0,
		       sizeof(qat_cookie->qat_ocf_iv_buf));
		crypto_read_iv(crp, qat_cookie->qat_ocf_iv_buf);
		pOpData->iv = qat_cookie->qat_ocf_iv_buf_paddr;
		pOpData->pIv = qat_cookie->qat_ocf_iv_buf;
		pOpData->ivLenInBytes = csp->csp_ivlen;
	}

	/* GCM/CCM - load AAD to separated buffer
	 * AES+SHA - load AAD to first flat in SGL */
	status = qat_ocf_load_aad(crp, qat_cookie);
	if (CPA_STATUS_SUCCESS != status)
		goto fail;

	/* Load source buffer */
	args.crp_op = crp;
	args.qat_cookie = qat_cookie;
	args.pOpData = pOpData;
	args.error = EIO;
	args.mapped = false;
	status = bus_dmamap_load_crp_buffer(qat_cookie->src_dma_mem.dma_tag,
					    qat_cookie->src_dma_mem.dma_map,
					    &crp->crp_buf,
					    qat_ocf_crypto_load_buf_cb,
					    &args,
					    BUS_DMA_NOWAIT);
	if (status == 0 && args.mapped)
		qat_cookie->src_map_loaded = true;
	if (status == 0)
		status = args.error;
	if (status != 0)
		goto fail;
	pOpData->srcBuffer = qat_cookie->src_buffer_list_paddr;
	pOpData->srcBufferLen = CPA_DP_BUFLIST;

	/* Load destination buffer */
	if (CRYPTO_HAS_OUTPUT_BUFFER(crp)) {
		args.error = EIO;
		args.mapped = false;
		status =
		    bus_dmamap_load_crp_buffer(qat_cookie->dst_dma_mem.dma_tag,
					       qat_cookie->dst_dma_mem.dma_map,
					       &crp->crp_obuf,
					       qat_ocf_crypto_load_obuf_cb,
					       &args,
					       BUS_DMA_NOWAIT);
		if (status == 0 && args.mapped)
			qat_cookie->dst_map_loaded = true;
		if (status == 0)
			status = args.error;
		if (status != 0)
			goto fail;
		pOpData->dstBuffer = qat_cookie->dst_buffer_list_paddr;
		pOpData->dstBufferLen = CPA_DP_BUFLIST;
	} else {
		pOpData->dstBuffer = pOpData->srcBuffer;
		pOpData->dstBufferLen = pOpData->srcBufferLen;
	}

	if (CPA_TRUE == is_use_sep_digest(csp))
		pOpData->digestResult = qat_cookie->qat_ocf_digest_paddr;
	else
		pOpData->digestResult = 0UL;

	/* GMAC - aka zero length buffer */
	if (CPA_TRUE == is_gmac_exception(csp))
		pOpData->messageLenToCipherInBytes = 0;

fail:
	return status;
}

static int
qat_ocf_check_input(device_t dev, struct cryptop *crp)
{
	const struct crypto_session_params *csp;
	csp = crypto_get_params(crp->crp_session);

	if (crypto_buffer_len(&crp->crp_buf) > QAT_OCF_MAX_LEN)
		return E2BIG;

	if (CPA_TRUE == is_sep_aad_supported(csp) &&
	    (crp->crp_aad_length > ICP_QAT_FW_CCM_GCM_AAD_SZ_MAX))
		return EBADMSG;

	return 0;
}

static int
qat_ocf_attempt(device_t dev, struct cryptop *crp,
    struct qat_ocf_cookie **retained, bool local)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	int rc = 0;
	struct qat_ocf_dsession *qat_dsession = NULL;
	struct qat_ocf_session *qat_session = NULL;
	struct qat_ocf_instance *qat_instance = NULL;
	CpaCySymDpOpData *pOpData = NULL;
	struct qat_ocf_cookie *qat_cookie = NULL;

	rc = qat_ocf_check_input(dev, crp);
	if (rc)
		goto fail;

	qat_dsession = crypto_get_driver_session(crp->crp_session);

	if (CRYPTO_OP_IS_ENCRYPT(crp->crp_op))
		qat_session = &qat_dsession->encSession;
	else
		qat_session = &qat_dsession->decSession;
	qat_instance = qat_dsession->qatInstance;

	if (local && qat_pending_fault(&qat_pending_inject_retries))
		return ERESTART;
	/* Only the single head can retain a prepared cookie. */
	qat_cookie = *retained;
	if (qat_cookie != NULL) {
		pOpData = &qat_cookie->pOpdata;
		goto submit;
	}
	status = qat_ocf_cookie_alloc(qat_instance, &qat_cookie);
	if (CPA_STATUS_SUCCESS != status) {
		atomic_add_long(&qat_retry_cookie, 1);
		rc = ERESTART;
		goto fail;
	}

	qat_cookie->crp_op = crp;

	/* Common request fields */
	pOpData = &qat_cookie->pOpdata;
	pOpData->instanceHandle = qat_instance->cyInstHandle;
	pOpData->sessionCtx = NULL;

	/* Cipher fields */
	pOpData->cryptoStartSrcOffsetInBytes = crp->crp_payload_start;
	pOpData->messageLenToCipherInBytes = crp->crp_payload_length;
	/* Digest fields - any exceptions from this basic rules are covered
	 * in qat_ocf_load */
	pOpData->hashStartSrcOffsetInBytes = crp->crp_payload_start;
	pOpData->messageLenToHashInBytes = crp->crp_payload_length;

	status = qat_ocf_load(crp, qat_cookie);
	if (CPA_STATUS_SUCCESS != status) {
		device_printf(dev,
			      "unable to load OCF buffers to QAT DMA "
			      "transaction\n");
		rc = EIO;
		goto fail;
	}

	status = qat_ocf_cookie_dma_pre_sync(crp, pOpData);
	if (CPA_STATUS_SUCCESS != status) {
		device_printf(dev, "unable to sync DMA buffers\n");
		rc = EIO;
		goto fail;
	}

submit:
	if (local && qat_pending_fault(&qat_pending_inject_enqueue)) {
		rc = ERESTART;
		goto fail;
	}
	if (local && qat_pending_fault(&qat_pending_inject_error)) {
		rc = EIO;
		goto fail;
	}
	KASSERT(!qat_owner_nolock || local, ("QAT exclusive owner bypass"));
	if (!qat_owner_nolock)
		mtx_lock(&qat_instance->cyInstMtx);
	/* Session initialization at the first request. It's done
	 * in such way to overcome missing QAT specific session data
	 * such like AAD length and limited possibility to update
	 * QAT session while handling traffic.
	 */
	if (NULL == qat_session->sessionCtx) {
		status =
		    qat_ocf_session_init(dev, crp, qat_instance, qat_session);
		if (CPA_STATUS_SUCCESS != status) {
			if (!qat_owner_nolock)
				mtx_unlock(&qat_instance->cyInstMtx);
			device_printf(dev, "unable to init session\n");
			rc = EIO;
			goto fail;
		}
	} else {
		status = qat_ocf_handle_session_update(qat_dsession, crp);
		if (CPA_STATUS_RESOURCE == status) {
			atomic_add_long(&qat_retry_session, 1);
			if (!qat_owner_nolock)
				mtx_unlock(&qat_instance->cyInstMtx);
			rc = ERESTART;
			goto fail;
		} else if (CPA_STATUS_SUCCESS != status) {
			if (!qat_owner_nolock)
				mtx_unlock(&qat_instance->cyInstMtx);
			rc = EIO;
			goto fail;
		}
	}
	pOpData->sessionCtx = qat_session->sessionCtx;
	status = cpaCySymDpEnqueueOp(pOpData, CPA_TRUE);
	if (!qat_owner_nolock)
		mtx_unlock(&qat_instance->cyInstMtx);
	if (CPA_STATUS_SUCCESS != status) {
		if (CPA_STATUS_RETRY == status) {
			atomic_add_long(&qat_retry_enqueue, 1);
			rc = ERESTART;
			goto fail;
		}
		device_printf(dev,
			      "unable to send request. Status: %d\n",
			      status);
		rc = EIO;
		goto fail;
	}

	/* The callback may already have freed crp and cookie. Do not touch them. */
	*retained = NULL;
	return 0;
fail:
	if (rc == ERESTART && local) {
		*retained = qat_cookie;
		return rc;
	}
	if (qat_cookie) {
		qat_ocf_cookie_dma_unload(crp, pOpData);
		qat_ocf_cookie_free(qat_instance, qat_cookie);
	}
	*retained = NULL;
	return rc;
}

/* pending_mtx protects admission and one-owner state, never DMA preparation. */
static void
qat_pending_kick_locked(struct qat_ocf_instance *inst)
{
	mtx_assert(&inst->pending_mtx, MA_OWNED);
	if (inst->pending_count == 0 || inst->pending_busy || inst->pending_running ||
	    inst->pending_reclaim_waiting || inst->pending_notified)
		return;
	Cpa32U capacity, inflight;
	u_int threshold = MIN(atomic_load_int(&qat_pending_minfree), 64);
	if (threshold != 0 && icp_sal_SymGetInflightRequests(inst->cyInstHandle,
	    &capacity, &inflight) == CPA_STATUS_SUCCESS &&
	    (inflight >= capacity || capacity - inflight < MIN(threshold, capacity))) {
		inst->pending_credit_waits++;
		/* Inflight is decremented after this OCF callback. Never rely on
		 * another callback existing, even for a one-entry test ring. */
		if (!inst->pending_fallback) {
			inst->pending_fallback = true;
			taskqueue_enqueue_timeout(inst->pending_tq, &inst->pending_task, -1);
		}
		return;
	}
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
qat_pending_drain(struct qat_ocf_instance *inst, u_int limit, bool inline_owner)
{
	struct cryptop *crp;
	struct qat_ocf_cookie *cookie;
	int error;

	/* A single owner is claimed before entry; never prepare under the lock. */
	for (u_int budget = 0; budget < limit; budget++) {
		mtx_lock(&inst->pending_mtx);
		if (inst->pending_busy || inst->pending_count == 0 ||
		    inst->pending_reclaim_waiting) {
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
		if (inline_owner)
			inst->pending_inline_requests++;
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

static void
qat_pending_worker(void *arg, int pending)
{
	struct qat_ocf_instance *inst = arg;

	mtx_lock(&inst->pending_mtx);
	inst->pending_notified = false;
	inst->pending_fallback = false;
	/* A scheduled fallback may arrive while an inline owner is active. */
	if (inst->pending_running || inst->pending_reclaim_waiting) {
		mtx_unlock(&inst->pending_mtx);
		return;
	}
	inst->pending_running = true;
	inst->pending_runs++;
	mtx_unlock(&inst->pending_mtx);
	qat_pending_drain(inst, 64, false);
}

static int
qat_ocf_process(device_t dev, struct cryptop *crp, int hint)
{
	struct qat_ocf_softc *sc = device_get_softc(dev);
	struct qat_ocf_dsession *ds = crypto_get_driver_session(crp->crp_session);
	struct qat_ocf_instance *inst = ds->qatInstance;
	struct qat_ocf_cookie *cookie = NULL;
	bool local, queued, inline_owner = false;
	u_int inline_limit;
	u_int cap;
	int error;

	error = qat_ocf_check_input(dev, crp);
	if (error != 0)
		goto done;
	mtx_lock(&inst->pending_mtx);
	local = qat_owner_nolock || atomic_load_int(&qat_pending_enable) != 0 ||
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
		queued = inst->pending_busy || inst->pending_running ||
		    inst->pending_reclaim_waiting || inst->pending_count != 0 ||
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
		inline_limit = MIN(atomic_load_int(&qat_pending_inline), 64);
		if (inline_limit != 0) {
			inline_owner = true;
			inst->pending_running = true;
			inst->pending_inline_drains++;
		}
	}
	mtx_unlock(&inst->pending_mtx);
	error = qat_ocf_attempt(dev, crp, &cookie, local);
	if (local) {
		qat_pending_finish(inst, crp, cookie, error);
		if (inline_owner) {
			if (error == ERESTART) {
				mtx_lock(&inst->pending_mtx);
				inst->pending_running = false;
				if (inst->pending_generation != inst->pending_attempt_generation)
					qat_pending_kick_locked(inst);
				mtx_unlock(&inst->pending_mtx);
			} else {
				qat_pending_drain(inst, inline_limit, true);
			}
		}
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
	uint64_t v[13];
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
		v[10] = inst->pending_credit_waits;
		v[11] = inst->pending_inline_drains; v[12] = inst->pending_inline_requests;
		mtx_unlock(&inst->pending_mtx);
		sbuf_printf(sb, "%s%d:pending=%ju,busy=%ju,admitted=%ju,submitted=%ju,retries=%ju,full=%ju,errors=%ju,highwater=%ju,runs=%ju,kicks=%ju,credit_waits=%ju,inline_drains=%ju,inline_requests=%ju",
		    i ? " " : "", i, (uintmax_t)v[0], (uintmax_t)v[1], (uintmax_t)v[2],
		    (uintmax_t)v[3], (uintmax_t)v[4], (uintmax_t)v[5], (uintmax_t)v[6],
		    (uintmax_t)v[7], (uintmax_t)v[8], (uintmax_t)v[9], (uintmax_t)v[10], (uintmax_t)v[11], (uintmax_t)v[12]);
	}
	sx_sunlock(&sc->control_sx);
	error = sbuf_finish(sb);
	sbuf_delete(sb);
	return error;
}

static void
qat_ocf_identify(driver_t *drv, device_t parent)
{
	if (device_find_child(parent, "qat_ocf", DEVICE_UNIT_ANY) == NULL &&
	    BUS_ADD_CHILD(parent, 200, "qat_ocf", DEVICE_UNIT_ANY) == 0)
		device_printf(parent, "qat_ocf: could not attach!");
}

static int
qat_ocf_probe(device_t dev)
{
	device_set_desc(dev, "QAT engine");
	return (BUS_PROBE_NOWILDCARD);
}

static CpaStatus
qat_ocf_get_irq_instances(CpaInstanceHandle *cyInstHandles,
			  Cpa16U cyInstHandlesSize,
			  Cpa16U *foundInstances)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	icp_accel_dev_t **pAdfInsts = NULL;
	icp_accel_dev_t *dev_addr = NULL;
	sal_t *baseAddr = NULL;
	sal_list_t *listTemp = NULL;
	CpaInstanceHandle cyInstHandle;
	CpaInstanceInfo2 info;
	Cpa16U numDevices;
	Cpa32U instCtr = 0;
	Cpa32U i;

	/* Get the number of devices */
	status = icp_amgr_getNumInstances(&numDevices);
	if (CPA_STATUS_SUCCESS != status)
		return status;

	/* Allocate memory to store addr of accel_devs */
	pAdfInsts =
	    malloc(numDevices * sizeof(icp_accel_dev_t *), M_QAT_OCF, M_WAITOK);

	/* Get ADF to return all accel_devs that support either
	 * symmetric or asymmetric crypto */
	status = icp_amgr_getAllAccelDevByCapabilities(
	    (ICP_ACCEL_CAPABILITIES_CRYPTO_SYMMETRIC), pAdfInsts, &numDevices);
	if (CPA_STATUS_SUCCESS != status) {
		free(pAdfInsts, M_QAT_OCF);
		return status;
	}

	for (i = 0; i < numDevices; i++) {
		dev_addr = (icp_accel_dev_t *)pAdfInsts[i];
		baseAddr = dev_addr->pSalHandle;
		if (NULL == baseAddr)
			continue;
		listTemp = baseAddr->sym_services;
		if (NULL == listTemp) {
			listTemp = baseAddr->crypto_services;
		}

		while (NULL != listTemp) {
			cyInstHandle = SalList_getObject(listTemp);
			status = cpaCyInstanceGetInfo2(cyInstHandle, &info);
			if (CPA_STATUS_SUCCESS != status)
				continue;
			listTemp = SalList_next(listTemp);
			if (CPA_TRUE == info.isPolled)
				continue;
			if (instCtr >= cyInstHandlesSize)
				break;
			cyInstHandles[instCtr++] = cyInstHandle;
		}
	}
	free(pAdfInsts, M_QAT_OCF);
	*foundInstances = instCtr;

	return CPA_STATUS_SUCCESS;
}

static CpaStatus
qat_ocf_start_instances(struct qat_ocf_softc *qat_softc, device_t dev)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	Cpa16U numInstances = 0;
	CpaInstanceHandle cyInstHandles[QAT_OCF_MAX_INSTANCES] = { 0 };
	CpaInstanceHandle cyInstHandle = NULL;
	Cpa32U startedInstances = 0;
	Cpa32U i;

	qat_softc->numCyInstances = 0;
	status = qat_ocf_get_irq_instances(cyInstHandles,
					   QAT_OCF_MAX_INSTANCES,
					   &numInstances);
	if (CPA_STATUS_SUCCESS != status)
		return status;

	for (i = 0; i < numInstances; i++) {
		struct qat_ocf_instance *qat_ocf_instance;
		bool pool_initialized = false;
		bool pending_initialized = false;

		cyInstHandle = cyInstHandles[i];
		if (!cyInstHandle)
			continue;

		/* Starting instance */
		status = cpaCyStartInstance(cyInstHandle);
		if (CPA_STATUS_SUCCESS != status) {
			device_printf(qat_softc->sc_dev,
				      "unable to get start instance\n");
			continue;
		}

		qat_ocf_instance = &qat_softc->cyInstHandles[startedInstances];
		qat_ocf_instance->cyInstHandle = cyInstHandle;
		qat_ocf_instance->softc = qat_softc;
		mtx_init(&qat_ocf_instance->cyInstMtx,
			 "Instance MTX",
			 NULL,
			 MTX_DEF);

		status =
		    cpaCySetAddressTranslation(cyInstHandle, qatVirtToPhys);
		if (CPA_STATUS_SUCCESS != status) {
			device_printf(qat_softc->sc_dev,
				      "unable to add virt to phys callback\n");
			goto fail;
		}

		status = cpaCySymDpRegCbFunc(cyInstHandle, symDpCallback);
		if (CPA_STATUS_SUCCESS != status) {
			device_printf(qat_softc->sc_dev,
				      "unable to add user callback\n");
			goto fail;
		}

		/* Initialize cookie pool */
		status = qat_ocf_cookie_pool_init(qat_ocf_instance, dev);
		if (CPA_STATUS_SUCCESS != status) {
			device_printf(qat_softc->sc_dev,
				      "unable to create cookie pool\n");
			goto fail;
		}
		pool_initialized = true;

		mtx_init(&qat_ocf_instance->pending_mtx, "QAT pending", NULL, MTX_DEF);
		qat_ocf_instance->pending_count = 0;
		qat_ocf_instance->pending_head = 0;
		qat_ocf_instance->pending_busy = false;
		qat_ocf_instance->pending_running = false;
		qat_ocf_instance->pending_fallback = false;
		qat_ocf_instance->pending_notified = false;
		qat_ocf_instance->pending_cookie = NULL;
		qat_ocf_instance->pending_tq = taskqueue_create("qat_pending", M_WAITOK,
		    taskqueue_thread_enqueue, &qat_ocf_instance->pending_tq);
		TIMEOUT_TASK_INIT(qat_ocf_instance->pending_tq,
		    &qat_ocf_instance->pending_task, 0, qat_pending_worker, qat_ocf_instance);
		pending_initialized = true;
		if (taskqueue_start_threads(&qat_ocf_instance->pending_tq, 1, PI_NET,
		    "qat_pending_%u", startedInstances) != 0) {
			status = CPA_STATUS_RESOURCE;
			goto fail;
		}

		/* Disable forcing HW MAC validation for AEAD */
		status = icp_sal_setForceAEADMACVerify(cyInstHandle, CPA_FALSE);
		if (CPA_STATUS_SUCCESS != status) {
			device_printf(
			    qat_softc->sc_dev,
			    "unable to disable AEAD HW MAC verification\n");
			goto fail;
		}

		qat_ocf_instance->driver_id = qat_softc->cryptodev_id;

		startedInstances++;
		continue;
	fail:
		if (pending_initialized) {
			taskqueue_drain_timeout(qat_ocf_instance->pending_tq,
			    &qat_ocf_instance->pending_task);
			taskqueue_free(qat_ocf_instance->pending_tq);
			mtx_destroy(&qat_ocf_instance->pending_mtx);
		}
		if (pool_initialized)
			qat_ocf_cookie_pool_deinit(qat_ocf_instance);
		mtx_destroy(&qat_ocf_instance->cyInstMtx);

		/* Stop instance */
		status = cpaCyStopInstance(cyInstHandle);
		if (CPA_STATUS_SUCCESS != status)
			device_printf(qat_softc->sc_dev,
				      "unable to stop the instance\n");
	}
	qat_softc->numCyInstances = startedInstances;

	return CPA_STATUS_SUCCESS;
}

static CpaStatus
qat_ocf_stop_instances(struct qat_ocf_softc *qat_softc)
{
	CpaStatus status = CPA_STATUS_SUCCESS;
	int i;

	for (i = 0; i < qat_softc->numCyInstances; i++) {
		struct qat_ocf_instance *qat_instance;

		qat_instance = &qat_softc->cyInstHandles[i];
		/* No sessions remain; drain workers before reclaiming their instance. */
		taskqueue_drain_timeout(qat_instance->pending_tq,
		    &qat_instance->pending_task);
		KASSERT(qat_instance->pending_count == 0 &&
		    !qat_instance->pending_busy && qat_instance->pending_cookie == NULL,
		    ("QAT pending work at stop"));
		taskqueue_free(qat_instance->pending_tq);
		mtx_destroy(&qat_instance->pending_mtx);
		status = cpaCyStopInstance(qat_instance->cyInstHandle);
		if (CPA_STATUS_SUCCESS != status) {
			pr_err("QAT: stopping instance id: %d failed\n", i);
			continue;
		}
		qat_ocf_cookie_pool_deinit(qat_instance);
		mtx_destroy(&qat_instance->cyInstMtx);
	}

	qat_softc->numCyInstances = 0;

	return status;
}

static int
qat_ocf_deinit(struct qat_ocf_softc *qat_softc)
{
	int status = 0;
	CpaStatus cpaStatus;
	mtx_lock(&qat_softc->state_mtx);
	if (qat_softc->active_sessions != 0) {
		mtx_unlock(&qat_softc->state_mtx);
		return EBUSY;
	}
	for (int i = 0; i < qat_softc->numCyInstances; i++) {
		struct qat_ocf_instance *inst = &qat_softc->cyInstHandles[i];
		mtx_lock(&inst->pending_mtx);
		bool busy = inst->pending_busy || inst->pending_running || inst->pending_count != 0;
		mtx_unlock(&inst->pending_mtx);
		if (busy) {
			mtx_unlock(&qat_softc->state_mtx);
			return EBUSY;
		}
	}
	qat_softc->accepting_sessions = false;
	mtx_unlock(&qat_softc->state_mtx);
	taskqueue_drain_timeout(taskqueue_thread, &qat_softc->reclaim_task);
	taskqueue_drain_timeout(taskqueue_thread, &qat_softc->unblock_task);

	if (qat_softc->cryptodev_id >= 0) {
		crypto_unregister_all(qat_softc->cryptodev_id);
		qat_softc->cryptodev_id = -1;
	}

	/* Stop QAT instances */
	cpaStatus = qat_ocf_stop_instances(qat_softc);
	if (CPA_STATUS_SUCCESS != cpaStatus) {
		device_printf(qat_softc->sc_dev, "unable to stop instances\n");
		status = EIO;
	}

	return status;
}

static int
qat_ocf_init(struct qat_ocf_softc *qat_softc)
{
	int32_t cryptodev_id;

	/* Starting instances for OCF */
	if (qat_ocf_start_instances(qat_softc, qat_softc->sc_dev)) {
		device_printf(qat_softc->sc_dev,
			      "unable to get QAT IRQ instances\n");
		goto fail;
	}

	/* Register only if instances available */
	if (qat_softc->numCyInstances == 0)
		goto fail;
	{
		cryptodev_id =
		    crypto_get_driverid(qat_softc->sc_dev,
					sizeof(struct qat_ocf_dsession),
					CRYPTOCAP_F_HARDWARE);
		if (cryptodev_id < 0) {
			device_printf(qat_softc->sc_dev,
				      "cannot initialize!\n");
			goto fail;
		}
		qat_softc->cryptodev_id = cryptodev_id;
	}
	mtx_lock(&qat_softc->state_mtx);
	qat_softc->accepting_sessions = qat_softc->numCyInstances != 0;
	mtx_unlock(&qat_softc->state_mtx);

	return 0;
fail:
	qat_ocf_deinit(qat_softc);

	return ENXIO;
}

static int
qat_ocf_sysctl_instances(SYSCTL_HANDLER_ARGS)
{
	struct qat_ocf_softc *sc = device_get_softc((device_t)arg1);
	u_int counts[QAT_OCF_MAX_INSTANCES];
	struct sbuf *sb;
	int count, i, error;

	/* Snapshot under the control/session locks; formatting can sleep. */
	sx_slock(&sc->control_sx);
	mtx_lock(&sc->state_mtx);
	count = sc->numCyInstances;
	memcpy(counts, sc->instance_sessions, sizeof(counts));
	mtx_unlock(&sc->state_mtx);
	sx_sunlock(&sc->control_sx);
	sb = sbuf_new_for_sysctl(NULL, NULL, 128, req);
	if (sb == NULL)
		return ENOMEM;
	for (i = 0; i < count; i++)
		sbuf_printf(sb, "%s%d:%u", i == 0 ? "" : " ", i, counts[i]);
	error = sbuf_finish(sb);
	sbuf_delete(sb);
	return error;
}

static int qat_ocf_sysctl_handle(SYSCTL_HANDLER_ARGS)
{
	struct qat_ocf_softc *qat_softc = NULL;
	int ret = 0;
	device_t dev = arg1;
	u_int enabled;

	qat_softc = device_get_softc(dev);
	sx_xlock(&qat_softc->control_sx);
	enabled = qat_softc->enabled;

	ret = sysctl_handle_int(oidp, &enabled, 0, req);
	if (ret || !req->newptr) {
		sx_xunlock(&qat_softc->control_sx);
		return (ret);
	}

	if (qat_softc->enabled != enabled) {
		if (enabled) {
			ret = qat_ocf_init(qat_softc);

		} else {
			ret = qat_ocf_deinit(qat_softc);
		}

		if (!ret)
			qat_softc->enabled = enabled;
	}

	sx_xunlock(&qat_softc->control_sx);
	return ret;
}

static int
qat_ocf_attach(device_t dev)
{
	int status;
	struct qat_ocf_softc *qat_softc;

	qat_softc = device_get_softc(dev);
	qat_softc->sc_dev = dev;
	qat_softc->cryptodev_id = -1;
	qat_softc->enabled = 1;
	mtx_init(&qat_softc->state_mtx, "QAT OCF state", NULL, MTX_DEF);
	sx_init(&qat_softc->control_sx, "QAT OCF control");
	STAILQ_INIT(&qat_softc->retired);
	TIMEOUT_TASK_INIT(taskqueue_thread, &qat_softc->reclaim_task, 0,
	    qat_ocf_reclaim, qat_softc);
	TIMEOUT_TASK_INIT(taskqueue_thread, &qat_softc->unblock_task, 0,
	    qat_ocf_unblock, qat_softc);
	SYSCTL_ADD_UINT(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "deferred_sessions", CTLFLAG_RD, &qat_softc->deferred_sessions, 0,
	    "Sessions awaiting safe QAT context removal");
	SYSCTL_ADD_UINT(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "reclaimed_sessions", CTLFLAG_RD, &qat_softc->reclaimed_sessions, 0,
	    "Deferred sessions successfully reclaimed");
	SYSCTL_ADD_UINT(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "active_sessions", CTLFLAG_RD, &qat_softc->active_sessions, 0,
	    "Sessions holding QAT instance resources");

	SYSCTL_ADD_PROC(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "instance_sessions", CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE,
	    dev, 0, qat_ocf_sysctl_instances, "A",
	    "Per-instance active and retiring OCF sessions");
	SYSCTL_ADD_PROC(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "pending_stats", CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE,
	    dev, 0, qat_pending_stats, "A", "Per-instance bounded pending queue counters");
	qat_softc->rc =
	    SYSCTL_ADD_PROC(device_get_sysctl_ctx(dev),
			    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)),
			    OID_AUTO,
			    "enable",
			    CTLTYPE_INT | CTLFLAG_RWTUN | CTLFLAG_MPSAFE,
			    dev,
			    0,
			    qat_ocf_sysctl_handle,
			    "I",
			    "QAT OCF support enablement");

	if (!qat_softc->rc) {
		status = ENOMEM;
		goto fail;
	}
	if (qat_softc->enabled) {
		status = qat_ocf_init(qat_softc);
		if (status) {
			device_printf(dev, "qat_ocf init failed\n");
			goto fail;
		}
	}

	return 0;
fail:
	qat_ocf_deinit(qat_softc);
	sx_destroy(&qat_softc->control_sx);
	mtx_destroy(&qat_softc->state_mtx);
	return (status);
}

static int
qat_ocf_detach(device_t dev)
{
	struct qat_ocf_softc *qat_softc = device_get_softc(dev);
	int error;

	sx_xlock(&qat_softc->control_sx);
	error = qat_ocf_deinit(qat_softc);
	sx_xunlock(&qat_softc->control_sx);
	if (error == 0) {
		sx_destroy(&qat_softc->control_sx);
		mtx_destroy(&qat_softc->state_mtx);
	}
	return error;
}

static device_method_t qat_ocf_methods[] =
    { DEVMETHOD(device_identify, qat_ocf_identify),
      DEVMETHOD(device_probe, qat_ocf_probe),
      DEVMETHOD(device_attach, qat_ocf_attach),
      DEVMETHOD(device_detach, qat_ocf_detach),

      /* Cryptodev interface */
      DEVMETHOD(cryptodev_probesession, qat_ocf_probesession),
      DEVMETHOD(cryptodev_newsession, qat_ocf_newsession),
      DEVMETHOD(cryptodev_freesession, qat_ocf_freesession),
      DEVMETHOD(cryptodev_process, qat_ocf_process),

      DEVMETHOD_END };

static driver_t qat_ocf_driver = {
	.name = "qat_ocf",
	.methods = qat_ocf_methods,
	.size = sizeof(struct qat_ocf_softc),
};

DRIVER_MODULE_ORDERED(qat,
		      nexus,
		      qat_ocf_driver,
		      NULL,
		      NULL,
		      SI_ORDER_ANY);
MODULE_VERSION(qat, 1);
MODULE_DEPEND(qat, qat_c62x, 1, 1, 1);
MODULE_DEPEND(qat, qat_200xx, 1, 1, 1);
MODULE_DEPEND(qat, qat_c3xxx, 1, 1, 1);
MODULE_DEPEND(qat, qat_c4xxx, 1, 1, 1);
MODULE_DEPEND(qat, qat_dh895xcc, 1, 1, 1);
MODULE_DEPEND(qat, qat_4xxx, 1, 1, 1);
MODULE_DEPEND(qat, crypto, 1, 1, 1);
MODULE_DEPEND(qat, qat_common, 1, 1, 1);
MODULE_DEPEND(qat, qat_api, 1, 1, 1);
MODULE_DEPEND(qat, linuxkpi, 1, 1, 1);
