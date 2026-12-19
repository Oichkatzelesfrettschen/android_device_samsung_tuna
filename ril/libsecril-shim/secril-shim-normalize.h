#ifndef __SECRIL_SHIM_NORMALIZE_H__
#define __SECRIL_SHIM_NORMALIZE_H__

#include <limits.h>
#include <stddef.h>
#include <string.h>

#include <telephony/ril.h>

/* libril parses registration replies of a RIL at version 14 or below as
 * string arrays: 15 strings for voice, 6, 11 or 13 for data; any other
 * count, a NULL payload included, completes as INVALID_RESPONSE.
 * libsec-ril answers both requests with RIL_E_SUCCESS and a NULL payload
 * while the SIM is absent. Missing entries stay NULL, which libril reads
 * as the unknown registration state. */
#define SECRIL_VOICE_REG_STRINGS 15
#define SECRIL_DATA_REG_MAX_STRINGS 13

/* The smallest accepted count that holds every entry the reply carries;
 * entries past the largest count are ones libril never reads. */
static inline size_t secrilRegTarget(bool voice, size_t have)
{
	if (voice)
		return SECRIL_VOICE_REG_STRINGS;
	if (have <= 6)
		return 6;
	if (have <= 11)
		return 11;
	return SECRIL_DATA_REG_MAX_STRINGS;
}

static inline bool secrilRegAccepted(bool voice, const void *response, size_t responselen)
{
	size_t have = responselen / sizeof(char *);

	if (response == NULL)
		return false;
	if (voice)
		return have == SECRIL_VOICE_REG_STRINGS;
	return have == 6 || have == 11 || have == SECRIL_DATA_REG_MAX_STRINGS;
}

/* Fills out (SECRIL_VOICE_REG_STRINGS entries) and returns the string count
 * to send, or 0 when the reply already has an accepted shape. */
static inline size_t secrilNormalizeReg(bool voice, const void *response,
					size_t responselen, char **out)
{
	size_t have = response ? responselen / sizeof(char *) : 0;
	size_t want = secrilRegTarget(voice, have);
	size_t i;

	if (secrilRegAccepted(voice, response, responselen))
		return 0;
	for (i = 0; i < want; i++)
		out[i] = i < have ? ((char *const *)response)[i] : NULL;
	return want;
}

/* libril completes RIL_REQUEST_OPERATOR as INVALID_RESPONSE unless the
 * reply is 3 strings; libsec-ril sends NULL while no network is selected.
 * NULL entries reach the framework as empty names. */
#define SECRIL_OPERATOR_STRINGS 3

/* libril accepts signal strength only as RIL_SignalStrength_v8 or _v10.
 * libsec-ril answers RIL_REQUEST_SIGNAL_STRENGTH with a 48-byte
 * RIL_SignalStrength_v6 whose unset fields hold -1. A v5 or v6 payload is
 * widened to v10; an LTE field the source lacks or leaves at -1 carries the
 * ril.h unavailable value (99 for the signal strength, INT_MAX for the
 * rest). Returns false for a payload it leaves alone. */
static inline bool secrilWidenSignal(const void *data, size_t len,
				     RIL_SignalStrength_v10 *out)
{
	const RIL_SignalStrength_v6 *v6 = (const RIL_SignalStrength_v6 *)data;

	if (data == NULL)
		return false;
	if (len != sizeof(RIL_SignalStrength_v5) && len != sizeof(RIL_SignalStrength_v6))
		return false;
	memset(out, 0, sizeof(*out));
	out->GW_SignalStrength = v6->GW_SignalStrength;
	out->CDMA_SignalStrength = v6->CDMA_SignalStrength;
	out->EVDO_SignalStrength = v6->EVDO_SignalStrength;
	if (len == sizeof(RIL_SignalStrength_v6)) {
		const RIL_LTE_SignalStrength *lte = &v6->LTE_SignalStrength;

		out->LTE_SignalStrength.signalStrength = lte->signalStrength == -1 ? 99 : lte->signalStrength;
		out->LTE_SignalStrength.rsrp = lte->rsrp == -1 ? INT_MAX : lte->rsrp;
		out->LTE_SignalStrength.rsrq = lte->rsrq == -1 ? INT_MAX : lte->rsrq;
		out->LTE_SignalStrength.rssnr = lte->rssnr == -1 ? INT_MAX : lte->rssnr;
		out->LTE_SignalStrength.cqi = lte->cqi == -1 ? INT_MAX : lte->cqi;
	} else {
		out->LTE_SignalStrength.signalStrength = 99;
		out->LTE_SignalStrength.rsrp = INT_MAX;
		out->LTE_SignalStrength.rsrq = INT_MAX;
		out->LTE_SignalStrength.rssnr = INT_MAX;
		out->LTE_SignalStrength.cqi = INT_MAX;
	}
	out->LTE_SignalStrength.timingAdvance = INT_MAX;
	out->TD_SCDMA_SignalStrength.rscp = INT_MAX;
	return true;
}

/* libsec-ril boots the modem from RIL_Init (Modem_Boot), and a failed boot
 * kills rild: its error path frees one buffer twice. init restarts rild
 * within seconds. After SECRIL_BOOT_FREE_TRIES boots in a row without a
 * modem answer, each further attempt waits before the boot, doubling from
 * 30 s up to 600 s, and the modem stays unbooted while it waits. */
#define SECRIL_BOOT_FREE_TRIES 3
#define SECRIL_BOOT_BACKOFF_MAX_S 600u

static inline unsigned secrilBootBackoff(int fails)
{
	unsigned s;
	int i;

	if (fails < SECRIL_BOOT_FREE_TRIES)
		return 0;
	s = 30;
	for (i = SECRIL_BOOT_FREE_TRIES; i < fails && s < SECRIL_BOOT_BACKOFF_MAX_S; i++)
		s *= 2;
	return s < SECRIL_BOOT_BACKOFF_MAX_S ? s : SECRIL_BOOT_BACKOFF_MAX_S;
}

/* The first radio state other than UNAVAILABLE that the shim sees means the
 * modem booted and answers; it resets the boot count once per rild process.
 * The RIL's threads and libril's state requests race to report it. A failed
 * reset rearms the claim so a later report retries. */
static inline bool secrilClaimAnswer(int *confirmed, bool answers)
{
	if (!answers || __atomic_load_n(confirmed, __ATOMIC_ACQUIRE))
		return false;
	return !__atomic_exchange_n(confirmed, 1, __ATOMIC_ACQ_REL);
}

static inline void secrilRearmAnswer(int *confirmed)
{
	__atomic_store_n(confirmed, 0, __ATOMIC_RELEASE);
}

/* A stored count outside 0..SECRIL_BOOT_COUNT_MAX is corrupt; the cap keeps
 * the count + 1 the shim stores within int. */
#define SECRIL_BOOT_COUNT_MAX 1000

static inline int secrilClampBootCount(int n)
{
	return n < 0 ? 0 : n > SECRIL_BOOT_COUNT_MAX ? SECRIL_BOOT_COUNT_MAX : n;
}

#endif /* __SECRIL_SHIM_NORMALIZE_H__ */
