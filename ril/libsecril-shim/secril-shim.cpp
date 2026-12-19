#include "secril-shim.h"
#include "secril-shim-normalize.h"

#include <unistd.h>

/* Count of modem boots in a row without a modem answer; see secrilBootBackoff. */
#define SECRIL_BOOT_PROP "vendor.secril.boot_attempts"

/* A copy of the original RIL function table. */
static const RIL_RadioFunctions *origRilFunctions;

static void onRadioStateSeen(RIL_RadioState state);

/* A copy of the ril environment passed to RIL_Init. */
static const struct RIL_Env *rilEnv;

/* The tuna variant we're running on. */
static int tunaVariant = VARIANT_INIT;

#if SHIM_UPGRADE_VERSION >= 7
/* For older RILs that do not support new commands RIL_REQUEST_VOICE_RADIO_TECH and
   RIL_UNSOL_VOICE_RADIO_TECH_CHANGED messages, decode the voice radio tech from
   radio state message and store it. Every time there is a change in Radio State
   check to see if voice radio tech changes and notify telephony
 */
static int voiceRadioTech = -1;

/* For older RILs that do not support new commands RIL_REQUEST_GET_CDMA_SUBSCRIPTION_SOURCE
   and RIL_UNSOL_CDMA_SUBSCRIPTION_SOURCE_CHANGED messages, decode the subscription
   source from radio state and store it. Every time there is a change in Radio State
   check to see if subscription source changed and notify telephony
 */
static int cdmaSubscriptionSource = -1;

/* For older RILs that do not send RIL_UNSOL_RESPONSE_SIM_STATUS_CHANGED, decode the
   SIM/RUIM state from radio state and store it. Every time there is a change in Radio State,
   check to see if SIM/RUIM status changed and notify telephony
 */
static int simRuimStatus = -1;
#endif


/* helper functions */
#if SHIM_UPGRADE_VERSION >= 7
static int decodeVoiceRadioTechnology(int radioState)
{
	switch (radioState) {
		case LEGACY_RADIO_STATE_SIM_NOT_READY:
		case LEGACY_RADIO_STATE_SIM_LOCKED_OR_ABSENT:
		case LEGACY_RADIO_STATE_SIM_READY:
			/* HAX: See GsmCdmaPhone.java --> phoneObjectUpdater(int newVoiceRadioTech)
			 * For v6 RILs with LTE_ON_CDMA mode, they ignore reported voice radio tech
			 * and assume 1xRTT. For toro(plus), we must do the same when upgrading RIL version. */
			if (tunaVariant == VARIANT_TORO || tunaVariant == VARIANT_TOROPLUS) {
				return RADIO_TECH_1xRTT;
			}
			return RADIO_TECH_UMTS;

		case LEGACY_RADIO_STATE_RUIM_NOT_READY:
		case LEGACY_RADIO_STATE_RUIM_READY:
		case LEGACY_RADIO_STATE_RUIM_LOCKED_OR_ABSENT:
		case LEGACY_RADIO_STATE_NV_NOT_READY:
		case LEGACY_RADIO_STATE_NV_READY:
			return RADIO_TECH_1xRTT;

		default:
			RLOGE("%s: invoked with incorrect RadioState!", __FUNCTION__);
			return -1;
	}
}

static int decodeCdmaSubscriptionSource(int radioState)
{
	switch (radioState) {
		case LEGACY_RADIO_STATE_SIM_NOT_READY:
		case LEGACY_RADIO_STATE_SIM_LOCKED_OR_ABSENT:
		case LEGACY_RADIO_STATE_SIM_READY:
		case LEGACY_RADIO_STATE_RUIM_NOT_READY:
		case LEGACY_RADIO_STATE_RUIM_READY:
		case LEGACY_RADIO_STATE_RUIM_LOCKED_OR_ABSENT:
			return CDMA_SUBSCRIPTION_SOURCE_RUIM_SIM;

		case LEGACY_RADIO_STATE_NV_NOT_READY:
		case LEGACY_RADIO_STATE_NV_READY:
			return CDMA_SUBSCRIPTION_SOURCE_NV;

		default:
			RLOGE("%s: invoked with incorrect RadioState!", __FUNCTION__);
			return -1;
    }
}

static int decodeSimStatus(int radioState)
{
	switch (radioState) {
		case LEGACY_RADIO_STATE_SIM_NOT_READY:
		case LEGACY_RADIO_STATE_RUIM_NOT_READY:
		case LEGACY_RADIO_STATE_NV_NOT_READY:
		case LEGACY_RADIO_STATE_NV_READY:
			return -1;

		case LEGACY_RADIO_STATE_SIM_LOCKED_OR_ABSENT:
		case LEGACY_RADIO_STATE_SIM_READY:
		case LEGACY_RADIO_STATE_RUIM_READY:
		case LEGACY_RADIO_STATE_RUIM_LOCKED_OR_ABSENT:
			return radioState;

		default:
			RLOGE("%s: invoked with incorrect RadioState!", __FUNCTION__);
			return -1;
	}
}

static bool is3gpp2(int radioTech)
{
	switch (radioTech) {
		case RADIO_TECH_IS95A:
		case RADIO_TECH_IS95B:
		case RADIO_TECH_1xRTT:
		case RADIO_TECH_EVDO_0:
		case RADIO_TECH_EVDO_A:
		case RADIO_TECH_EVDO_B:
		case RADIO_TECH_EHRPD:
			return true;

		default:
			return false;
	}
}
#endif

#if SHIM_UPGRADE_VERSION >= 7
static void onRequestCdmaGetSubscriptionSource(RIL_Token t)
{
	RIL_RadioState cdmaSubSourceState = origRilFunctions->onStateRequest();

	onRadioStateSeen(cdmaSubSourceState);

	if ((RADIO_STATE_UNAVAILABLE == cdmaSubSourceState) || (RADIO_STATE_OFF == cdmaSubSourceState)) {
		rilEnv->OnRequestComplete(t, RIL_E_RADIO_NOT_AVAILABLE, NULL, 0);
		return;
	}

	cdmaSubscriptionSource = decodeCdmaSubscriptionSource(cdmaSubSourceState);

	if (cdmaSubscriptionSource < 0) {
		rilEnv->OnRequestComplete(t, RIL_E_GENERIC_FAILURE, NULL, 0);
	} else {
		rilEnv->OnRequestComplete(t, RIL_E_SUCCESS, &cdmaSubscriptionSource, sizeof(int));
	}
}
#endif

#if SHIM_UPGRADE_VERSION >= 7
static void onRequestVoiceRadioTech(RIL_Token t)
{
	RIL_RadioState voiceRadioTechState = origRilFunctions->onStateRequest();

	onRadioStateSeen(voiceRadioTechState);

	if ((RADIO_STATE_UNAVAILABLE == voiceRadioTechState) || (RADIO_STATE_OFF == voiceRadioTechState)) {
		rilEnv->OnRequestComplete(t, RIL_E_RADIO_NOT_AVAILABLE, NULL, 0);
		return;
	}

	voiceRadioTech = decodeVoiceRadioTechnology(voiceRadioTechState);

	if (voiceRadioTech < 0) {
		rilEnv->OnRequestComplete(t, RIL_E_GENERIC_FAILURE, NULL, 0);
	} else {
		rilEnv->OnRequestComplete(t, RIL_E_SUCCESS, &voiceRadioTech, sizeof(int));
	}
}
#endif

static bool onRequestGetRadioCapability(RIL_Token t)
{
	int raf = RAF_UNKNOWN;
	if (tunaVariant == VARIANT_MAGURO) {
		raf = RAF_GSM | RAF_GPRS | RAF_EDGE | RAF_HSUPA | RAF_HSDPA | RAF_HSPA | RAF_HSPAP | RAF_UMTS;
	} else if (tunaVariant == VARIANT_TORO || tunaVariant == VARIANT_TOROPLUS) {
		raf = RAF_LTE | RAF_IS95A | RAF_IS95B | RAF_1xRTT | RAF_EVDO_0 | RAF_EVDO_A | RAF_EVDO_B | RAF_EHRPD;
	}
	if (CC_LIKELY(raf != RAF_UNKNOWN)) {
		RIL_RadioCapability rc[1] =
		{
			{ /* rc[0] */
				RIL_RADIO_CAPABILITY_VERSION, /* version */
				0, /* session */
				RC_PHASE_CONFIGURED, /* phase */
				raf, /* rat */
				{ /* logicalModemUuid */
					0,
				},
				RC_STATUS_SUCCESS /* status */
			}
		};
		rilEnv->OnRequestComplete(t, RIL_E_SUCCESS, rc, sizeof(rc));
		return true;
	}
	return false;
}

static void onRequestShim(int request, void *data, size_t datalen, RIL_Token t)
{
	switch (request) {
#if SHIM_UPGRADE_VERSION >= 7
		case RIL_REQUEST_CDMA_GET_SUBSCRIPTION_SOURCE:
			RLOGI("%s: got request %s: replying with our implementation!", __FUNCTION__, requestToString(request));
			onRequestCdmaGetSubscriptionSource(t);
			return;
		case RIL_REQUEST_VOICE_RADIO_TECH:
			RLOGI("%s: got request %s: replying with our implementation!", __FUNCTION__, requestToString(request));
			onRequestVoiceRadioTech(t);
			return;
#endif
		/* libsec-ril predates RIL_REQUEST_DEVICE_IDENTITY and never answers
		 * it. GET_IMEI carries the only GSM identity it has; the completion
		 * below reshapes the reply, which reaches us under the same token. */
		case RIL_REQUEST_DEVICE_IDENTITY:
			RLOGI("%s: got request %s: sending GET_IMEI instead.", __FUNCTION__, requestToString(request));
			origRilFunctions->onRequest(RIL_REQUEST_GET_IMEI, NULL, 0, t);
			return;
		/* Necessary; RILJ may fake this for us if we reply not supported, but we can just implement it. */
		case RIL_REQUEST_GET_RADIO_CAPABILITY:
			if (CC_LIKELY(onRequestGetRadioCapability(t))) {
				RLOGI("%s: got request %s: replied with our implementation!", __FUNCTION__, requestToString(request));
				return;
			}
			/* Otherwise answer REQUEST_NOT_SUPPORTED like the requests below. */
			[[fallthrough]];
		/* The following requests were introduced post-4.3. */
		case RIL_REQUEST_SIM_TRANSMIT_APDU_BASIC:
		case RIL_REQUEST_SIM_OPEN_CHANNEL: /* !!! */
		case RIL_REQUEST_SIM_CLOSE_CHANNEL:
		case RIL_REQUEST_SIM_TRANSMIT_APDU_CHANNEL:
		case RIL_REQUEST_NV_READ_ITEM:
		case RIL_REQUEST_NV_WRITE_ITEM:
		case RIL_REQUEST_NV_WRITE_CDMA_PRL:
		case RIL_REQUEST_NV_RESET_CONFIG:
		case RIL_REQUEST_SET_UICC_SUBSCRIPTION:
		case RIL_REQUEST_ALLOW_DATA:
		case RIL_REQUEST_GET_HARDWARE_CONFIG:
		case RIL_REQUEST_SIM_AUTHENTICATION:
		case RIL_REQUEST_GET_DC_RT_INFO:
		case RIL_REQUEST_SET_DC_RT_INFO_RATE:
		case RIL_REQUEST_SET_DATA_PROFILE:
		case RIL_REQUEST_SHUTDOWN: /* TODO: Is there something we can do for RIL_REQUEST_SHUTDOWN ? */
		case RIL_REQUEST_SET_RADIO_CAPABILITY:
		case RIL_REQUEST_START_LCE:
		case RIL_REQUEST_STOP_LCE:
		case RIL_REQUEST_PULL_LCEDATA:
			RLOGW("%s: got request %s: replied with REQUEST_NOT_SUPPPORTED.", __FUNCTION__, requestToString(request));
			rilEnv->OnRequestComplete(t, RIL_E_REQUEST_NOT_SUPPORTED, NULL, 0);
			return;
	}

	RLOGD("%s: got request %s: forwarded to RIL.", __FUNCTION__, requestToString(request));
	origRilFunctions->onRequest(request, data, datalen, t);
}

#if SHIM_UPGRADE_VERSION >= 7
static RIL_RadioState onStateRequestShim()
{
	RIL_RadioState state = origRilFunctions->onStateRequest();

	onRadioStateSeen(state);
	if (state > RADIO_STATE_UNAVAILABLE) {
		state = RADIO_STATE_ON;
	}
	return state;
}
#endif

static void onCompleteGetSimStatus(RIL_Token t, RIL_Errno e, RIL_CardStatus_v5 *v5response)
{
	RIL_CardStatus_v6 *v6response = (RIL_CardStatus_v6 *)malloc(sizeof(RIL_CardStatus_v6));

	v6response->card_state = v5response->card_state;
	v6response->universal_pin_state = v5response->universal_pin_state;
	v6response->gsm_umts_subscription_app_index = v5response->gsm_umts_subscription_app_index;
	v6response->cdma_subscription_app_index = v5response->cdma_subscription_app_index;
	v6response->ims_subscription_app_index = -1;
	v6response->num_applications = v5response->num_applications;
	memcpy(v6response->applications, v5response->applications, sizeof(RIL_AppStatus) * 8);

	rilEnv->OnRequestComplete(t, e, v6response, sizeof(RIL_CardStatus_v6));

	free(v6response);
}

static void onRequestCompleteShim(RIL_Token t, RIL_Errno e, void *response, size_t responselen)
{
	int request;
	RequestInfo *pRI;

	pRI = (RequestInfo *)t;

	/* If pRI is null, this entire function is useless. */
	if (pRI == NULL) {
		goto null_token_exit;
	}

	request = pRI->pCI->requestNumber;

	switch (request) {
		case RIL_REQUEST_GET_SIM_STATUS:
			/* Android 7.0 mishandles RIL_CardStatus_v5.
			 * We can just fake a v6 response instead. */
			if (responselen == sizeof(RIL_CardStatus_v5)) {
				RLOGI("%s: got request %s: upgrading response.", __FUNCTION__, requestToString(request));
				onCompleteGetSimStatus(t, e, ((RIL_CardStatus_v5 *) response));
				return;
			}
			/* If this was already a v6 reply, continue as usual. */
			break;
		case RIL_REQUEST_VOICE_REGISTRATION_STATE:
		case RIL_REQUEST_DATA_REGISTRATION_STATE:
			if (e == RIL_E_SUCCESS) {
				char *reg[SECRIL_VOICE_REG_STRINGS];
				size_t n = secrilNormalizeReg(request == RIL_REQUEST_VOICE_REGISTRATION_STATE,
							      response, responselen, reg);

				if (n) {
					RLOGI("%s: got request %s: %zu-byte reply sent as %zu strings.", __FUNCTION__,
					      requestToString(request), response ? responselen : 0, n);
					rilEnv->OnRequestComplete(t, e, reg, n * sizeof(char *));
					return;
				}
			}
			break;
		case RIL_REQUEST_OPERATOR:
			if (e == RIL_E_SUCCESS && (response == NULL ||
						   responselen != SECRIL_OPERATOR_STRINGS * sizeof(char *))) {
				char *op[SECRIL_OPERATOR_STRINGS] = { NULL, NULL, NULL };
				size_t have = response ? responselen / sizeof(char *) : 0;
				size_t i;

				for (i = 0; i < have && i < SECRIL_OPERATOR_STRINGS; i++)
					op[i] = ((char **)response)[i];
				RLOGI("%s: got request %s: %zu-byte reply sent as %d strings.", __FUNCTION__,
				      requestToString(request), response ? responselen : 0, SECRIL_OPERATOR_STRINGS);
				rilEnv->OnRequestComplete(t, e, op, sizeof(op));
				return;
			}
			break;
		case RIL_REQUEST_SIGNAL_STRENGTH:
			if (e == RIL_E_SUCCESS && response != NULL) {
				RIL_SignalStrength_v10 ss;

				if (secrilWidenSignal(response, responselen, &ss)) {
					rilEnv->OnRequestComplete(t, e, &ss, sizeof(ss));
					return;
				}
				RLOGW("%s: got request %s: %zu-byte reply left as is.", __FUNCTION__,
				      requestToString(request), responselen);
			}
			break;
		case RIL_REQUEST_DEVICE_IDENTITY:
			/* The GET_IMEI reply is one string, response points at its
			 * characters (libril responseString() ignores responselen, and
			 * libsec-ril passes the string length there); DEVICE_IDENTITY
			 * answers IMEI, IMEISV, ESN and MEID. */
			if (e == RIL_E_SUCCESS && response != NULL) {
				char empty[] = "";
				char *identity[4] = { (char *) response, empty, empty, empty };
				RLOGI("%s: got request %s: answering from GET_IMEI.", __FUNCTION__, requestToString(request));
				rilEnv->OnRequestComplete(t, e, identity, sizeof(identity));
				return;
			}
			break;
	}

	RLOGD("%s: got request %s: forwarded to libril.", __FUNCTION__, requestToString(request));
null_token_exit:
	rilEnv->OnRequestComplete(t, e, response, responselen);
}

#if SHIM_UPGRADE_VERSION >= 7
static void onUnsolSimRefresh(const int *v6_sim_refresh)
{
	RIL_SimRefreshResponse_v7 *v7_sim_refresh = (RIL_SimRefreshResponse_v7 *)malloc(sizeof(RIL_SimRefreshResponse_v7));

	v7_sim_refresh->result = (RIL_SimRefreshResult)v6_sim_refresh[0];
	v7_sim_refresh->ef_id  = v6_sim_refresh[1];
	v7_sim_refresh->aid    = NULL;

	rilEnv->OnUnsolicitedResponse(RIL_UNSOL_SIM_REFRESH, v7_sim_refresh, sizeof(RIL_SimRefreshResponse_v7));

	free(v7_sim_refresh);
}
#endif

#if SHIM_UPGRADE_VERSION >= 7
static void onUnsolRadioStateChanged(RIL_RadioState newRadioState, const void *data, size_t datalen)
{
	if ((newRadioState > RADIO_STATE_UNAVAILABLE) && (newRadioState < RADIO_STATE_ON)) {
		int newVoiceRadioTech;
		int newCdmaSubscriptionSource;
		int newSimStatus;

		/* This is old RIL. Decode Subscription source and Voice Radio Technology
		 * from Radio State and send change notifications if there has been a change */
		newVoiceRadioTech = decodeVoiceRadioTechnology(newRadioState);
		if (newVoiceRadioTech != voiceRadioTech) {
			voiceRadioTech = newVoiceRadioTech;
			rilEnv->OnUnsolicitedResponse(RIL_UNSOL_VOICE_RADIO_TECH_CHANGED,
			                              &voiceRadioTech, sizeof(voiceRadioTech));
		}

		if (is3gpp2(newVoiceRadioTech)) {
			newCdmaSubscriptionSource = decodeCdmaSubscriptionSource(newRadioState);
			if (newCdmaSubscriptionSource != cdmaSubscriptionSource) {
				cdmaSubscriptionSource = newCdmaSubscriptionSource;
				rilEnv->OnUnsolicitedResponse(RIL_UNSOL_CDMA_SUBSCRIPTION_SOURCE_CHANGED,
				                              &cdmaSubscriptionSource, sizeof(cdmaSubscriptionSource));
			}
		}

		newSimStatus = decodeSimStatus(newRadioState);
		if (newSimStatus != simRuimStatus) {
			simRuimStatus = newSimStatus;
			rilEnv->OnUnsolicitedResponse(RIL_UNSOL_RESPONSE_SIM_STATUS_CHANGED, NULL, 0);
		}
	}
	/* Still need to forward RIL_UNSOL_RESPONSE_RADIO_STATE_CHANGED to libril */
	rilEnv->OnUnsolicitedResponse(RIL_UNSOL_RESPONSE_RADIO_STATE_CHANGED, data, datalen);
}
#endif

/* A radio state other than UNAVAILABLE means the modem booted and answers. */
static void onRadioStateSeen(RIL_RadioState state)
{
	static int confirmed;

	if (!secrilClaimAnswer(&confirmed, state != RADIO_STATE_UNAVAILABLE))
		return;
	if (property_set(SECRIL_BOOT_PROP, "0")) {
		RLOGW("%s: could not reset " SECRIL_BOOT_PROP, __FUNCTION__);
		secrilRearmAnswer(&confirmed);
	}
}

static void onUnsolicitedResponseShim(int unsolResponse, const void *data, size_t datalen)
{
	RIL_RadioState radioState = RADIO_STATE_UNAVAILABLE;

	/* The radio state handlers below call into the RIL, and a RIL thread can
	 * report a radio state change before RIL_Init returns. */
	if (unsolResponse == RIL_UNSOL_RESPONSE_RADIO_STATE_CHANGED &&
	    CC_UNLIKELY(__atomic_load_n(&origRilFunctions, __ATOMIC_ACQUIRE) == NULL)) {
		rilEnv->OnUnsolicitedResponse(unsolResponse, data, datalen);
		return;
	}

	if (unsolResponse == RIL_UNSOL_RESPONSE_RADIO_STATE_CHANGED) {
		radioState = origRilFunctions->onStateRequest();
		onRadioStateSeen(radioState);
	}

	switch (unsolResponse) {
		case RIL_UNSOL_SIGNAL_STRENGTH: {
			RIL_SignalStrength_v10 ss;

			if (secrilWidenSignal(data, datalen, &ss)) {
				rilEnv->OnUnsolicitedResponse(unsolResponse, &ss, sizeof(ss));
				return;
			}
			break;
		}
#if SHIM_UPGRADE_VERSION >= 7
		case RIL_UNSOL_SIM_REFRESH:
			/* Upgrade SIM_REFRESH to a RIL_SimRefreshResponse_v7 */
			RLOGI("%s: upgrading SIM_REFRESH to RIL_SimRefreshResponse_v7.", __FUNCTION__);
			onUnsolSimRefresh((const int *)data);
			return;
		case RIL_UNSOL_RESPONSE_RADIO_STATE_CHANGED:
			/* Uses old radio states to notify changes for voice radio tech, cdma sub src, and sim status. */
			RLOGI("%s: upgrading RESPONSE_RADIO_STATE_CHANGED.", __FUNCTION__);
			onUnsolRadioStateChanged(radioState, data, datalen);
			return;
#endif
	}

	rilEnv->OnUnsolicitedResponse(unsolResponse, data, datalen);
}

static void patchMem(void *libHandle, bool beforeRilInit)
{
	/* hSecOem is a nice symbol to use, it's in all 3 RILs and gives us easy
	 * access to the memory region we're generally most interested in. */
	uint8_t *hSecOem;

	/* MAX_TIMEOUT is used for a call to pthread_cond_timedwait_relative_np.
	 * The issue is bionic has switched to using absolute timeouts instead of
	 * relative timeouts, and a maximum time value can cause an overflow in
	 * the function converting relative to absolute timespecs if unpatched.
	 *
	 * By patching this to 0x01FFFFFF from 0x7FFFFFFF, the timeout should
	 * expire in about a year rather than 68 years, and the RIL should be good
	 * up until the year 2036 or so. */
	uint32_t *MAX_TIMEOUT;

	hSecOem = (uint8_t *)dlsym(libHandle, "hSecOem");
	if (CC_UNLIKELY(!hSecOem)) {
		RLOGE("%s: hSecOem could not be found!", __FUNCTION__);
		/* If hSecOem is not found we can still try the other patches. */
		goto timeout_patch;
	}

	RLOGD("%s: hSecOem found at %p!", __FUNCTION__, hSecOem);

	/* hSecOem-based patching. */
	switch (tunaVariant) {
		case VARIANT_MAGURO:
			if (!beforeRilInit) {
				/* 'ril features' is (only) used to enable/disable an extension
				 * to LAST_CALL_FAIL_CAUSE. Android had just been happily
				 * ignoring the extra data being sent, until it did introduce a
				 * vendor extension for LAST_CALL_FAIL_CAUSE in Android 6.0;
				 * of course it doesn't like this RIL's extra data now (crashes),
				 * so we need to disable it. rilFeatures is initialized in
				 * RIL_Init, so defer it until afterwards. */
				uint8_t *rilFeatures = hSecOem + 0x1918;

				RLOGD("%s: rilFeatures is currently %" PRIu8 "", __FUNCTION__, *rilFeatures);
				if (CC_LIKELY(*rilFeatures == 1)) {
					*rilFeatures = 0;
					RLOGI("%s: rilFeatures was changed to %" PRIu8 "", __FUNCTION__, *rilFeatures);
				} else {
					RLOGW("%s: rilFeatures was not 1; leaving alone", __FUNCTION__);
				}
			}
			break;
		case VARIANT_TORO:
			break;
		case VARIANT_TOROPLUS:
			break;
	}

timeout_patch:
	/* MAX_TIMEOUT patch, works the same for all RILs. */
	if (beforeRilInit) {
		MAX_TIMEOUT = (uint32_t *)dlsym(libHandle, "MAX_TIMEOUT");
		if (CC_UNLIKELY(!MAX_TIMEOUT)) {
			RLOGE("%s: MAX_TIMEOUT could not be found!", __FUNCTION__);
			return;
		}
		RLOGD("%s: MAX_TIMEOUT found at %p!", __FUNCTION__, MAX_TIMEOUT);
		RLOGD("%s: MAX_TIMEOUT is currently 0x%" PRIX32, __FUNCTION__, *MAX_TIMEOUT);
		if (CC_LIKELY(*MAX_TIMEOUT == 0x7FFFFFFF)) {
			*MAX_TIMEOUT = 0x01FFFFFF;
			RLOGI("%s: MAX_TIMEOUT was changed to 0x0%" PRIX32, __FUNCTION__, *MAX_TIMEOUT);
		} else {
			RLOGW("%s: MAX_TIMEOUT was not 0x7FFFFFFF; leaving alone", __FUNCTION__);
		}
	}
}

const RIL_RadioFunctions* RIL_Init(const struct RIL_Env *env, int argc, char **argv)
{
	RIL_RadioFunctions const* (*origRilInit)(const struct RIL_Env *env, int argc, char **argv);
	static RIL_RadioFunctions shimmedFunctions;
	static struct RIL_Env shimmedEnv;
	void *origRil;
	char propBuf[PROPERTY_VALUE_MAX];

	if (CC_LIKELY(tunaVariant == VARIANT_INIT)) {
		property_get("ro.product.subdevice", propBuf, "unknown");
		if (!strcmp(propBuf, "maguro")) {
			tunaVariant = VARIANT_MAGURO;
		} else if (!strcmp(propBuf, "toro")) {
			tunaVariant = VARIANT_TORO;
		} else if (!strcmp(propBuf, "toroplus")) {
			tunaVariant = VARIANT_TOROPLUS;
		} else {
			tunaVariant = VARIANT_UNKNOWN;
		}
		RLOGD("%s: got tuna variant: %i", __FUNCTION__, tunaVariant);
	}

	/* Shim the RIL_Env passed to the real RIL, saving a copy of the original */
	rilEnv = env;
	shimmedEnv = *env;
	shimmedEnv.OnRequestComplete = onRequestCompleteShim;
	shimmedEnv.OnUnsolicitedResponse = onUnsolicitedResponseShim;

	/* Open and Init the original RIL. */

	origRil = dlopen(RIL_LIB_PATH, RTLD_GLOBAL);
	if (CC_UNLIKELY(!origRil)) {
		RLOGE("%s: failed to load '" RIL_LIB_PATH  "': %s", __FUNCTION__, dlerror());
		return NULL;
	}

	origRilInit = (const RIL_RadioFunctions *(*)(const struct RIL_Env *, int, char **))(dlsym(origRil, "RIL_Init"));
	if (CC_UNLIKELY(!origRilInit)) {
		RLOGE("%s: couldn't find original RIL_Init!", __FUNCTION__);
		goto fail_after_dlopen;
	}

	/* Fix RIL issues by patching memory: pre-init pass. */
	patchMem(origRil, true);

	/* origRilInit boots the modem; hold the boot back after repeated failures. */
	{
		int attempts = secrilClampBootCount(property_get_int32(SECRIL_BOOT_PROP, 0));
		unsigned wait = secrilBootBackoff(attempts);

		if (wait) {
			RLOGW("%s: %d modem boots without a modem answer; waiting %u s before the next.",
			      __FUNCTION__, attempts, wait);
			/* sleep() returns the unslept seconds after a signal. */
			while (wait)
				wait = sleep(wait);
		}
		snprintf(propBuf, sizeof(propBuf), "%d", secrilClampBootCount(attempts + 1));
		if (property_set(SECRIL_BOOT_PROP, propBuf))
			RLOGW("%s: could not record the boot in " SECRIL_BOOT_PROP, __FUNCTION__);
	}

	/* The RIL's threads read this pointer while origRilInit runs. */
	__atomic_store_n(&origRilFunctions, origRilInit(&shimmedEnv, argc, argv), __ATOMIC_RELEASE);
	if (CC_UNLIKELY(!origRilFunctions)) {
		RLOGE("%s: the original RIL_Init derped.", __FUNCTION__);
		goto fail_after_dlopen;
	}

	/* Fix RIL issues by patching memory: post-init pass. */
	patchMem(origRil, false);

	/* The modem can leave UNAVAILABLE before origRilInit returns, while the
	 * early radio state path still skips onRadioStateSeen. */
	onRadioStateSeen(origRilFunctions->onStateRequest());

	/* Shim functions as needed. */
	shimmedFunctions = *origRilFunctions;
	shimmedFunctions.onRequest = onRequestShim;
#if SHIM_UPGRADE_VERSION >= 7
	shimmedFunctions.version = SHIM_UPGRADE_VERSION;
	shimmedFunctions.onStateRequest = onStateRequestShim;
#endif

	return &shimmedFunctions;

fail_after_dlopen:
	dlclose(origRil);
	return NULL;
}
