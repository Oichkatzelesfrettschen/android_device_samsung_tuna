/* Host regression check for secril-shim-normalize.h. The acceptance
 * predicates restate libril's checks (hardware/ril/libril/ril_service.cpp:
 * getVoiceRegistrationStateResponse, getDataRegistrationStateResponse,
 * currentSignalStrengthInd) for a RIL at version 14 or below.
 * Build: c++ -std=c++17 -Wall -Werror -I<ril include> normalize_test.cpp
 * -DSECRIL_PRE_FIX replays the shim before normalization; it must fail. */
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

#include <atomic>
#include <thread>

#include "../secril-shim-normalize.h"

static int failures;

#ifdef SECRIL_RACE_CONTROL
/* A claim with a window between its load and its store, the shape a plain
 * flag would have; the race check must fail on it. */
static bool claim_under_test(int *confirmed, bool answers)
{
	if (!answers || __atomic_load_n(confirmed, __ATOMIC_ACQUIRE))
		return false;
	for (volatile int k = 0; k < 2000; k++) {
	}
	__atomic_store_n(confirmed, 1, __ATOMIC_RELEASE);
	return true;
}
#else
#define claim_under_test secrilClaimAnswer
#endif

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* Restated from ril_service.cpp, independent of the header under test. */
static bool libril_reg_ok(bool voice, const void *resp, size_t len)
{
	size_t n = len / sizeof(char *);

	if (resp == NULL)
		return false;
	return voice ? n == 15 : (n == 6 || n == 11 || n == 13);
}

static bool libril_signal_ok(const void *resp, size_t len)
{
	return resp != NULL && (len == sizeof(RIL_SignalStrength_v8) || len == sizeof(RIL_SignalStrength_v10));
}

/* What the shim forwards to libril for a registration reply. */
static bool forward_reg(bool voice, const void *resp, size_t len, char **buf, const void **fresp, size_t *flen)
{
#ifdef SECRIL_PRE_FIX
	(void)voice; (void)buf;
	*fresp = resp; *flen = len;
	return false;
#else
	size_t n = secrilNormalizeReg(voice, resp, len, buf);
	*fresp = n ? (const void *)buf : resp;
	*flen = n ? n * sizeof(char *) : len;
	return n != 0;
#endif
}

static void forward_signal(const void *data, size_t len, RIL_SignalStrength_v10 *buf, const void **fd, size_t *fl)
{
#ifdef SECRIL_PRE_FIX
	(void)buf;
	*fd = data; *fl = len;
#else
	if (secrilWidenSignal(data, len, buf)) { *fd = buf; *fl = sizeof(*buf); }
	else { *fd = data; *fl = len; }
#endif
}

int main(void)
{
	char *buf[SECRIL_VOICE_REG_STRINGS];
	const void *fr; size_t fl;

	/* SIM absent: success with a NULL payload (measured on the device). */
	forward_reg(true, NULL, 0, buf, &fr, &fl);
	CHECK(libril_reg_ok(true, fr, fl));
	CHECK(fl != 0 && ((char **)fr)[0] == NULL);
	forward_reg(false, NULL, 0, buf, &fr, &fl);
	CHECK(libril_reg_ok(false, fr, fl));

	/* A short voice reply keeps its entries and pads with NULL. */
	char s1[] = "1", s2[] = "00a1", s3[] = "1234", s4[] = "3";
	char *voice4[4] = { s1, s2, s3, s4 };
	forward_reg(true, voice4, sizeof(voice4), buf, &fr, &fl);
	CHECK(libril_reg_ok(true, fr, fl));
	CHECK(((char **)fr)[0] == s1 && ((char **)fr)[3] == s4 && ((char **)fr)[14] == NULL);

	/* A data reply between accepted counts keeps every entry. */
	char *data8[8] = { s1, s2, s3, s4, NULL, NULL, s2, s3 };
	forward_reg(false, data8, sizeof(data8), buf, &fr, &fl);
	CHECK(libril_reg_ok(false, fr, fl) && fl == 11 * sizeof(char *));
	CHECK(((char **)fr)[6] == s2 && ((char **)fr)[7] == s3 && ((char **)fr)[10] == NULL);
	char *data12[12] = { s1, s2, s3, s4, NULL, NULL, s2, s3, s4, s1, s2, s3 };
	forward_reg(false, data12, sizeof(data12), buf, &fr, &fl);
	CHECK(libril_reg_ok(false, fr, fl) && fl == 13 * sizeof(char *) && ((char **)fr)[11] == s3);

	/* An accepted shape passes through untouched. */
	char *data6[6] = { s1, s2, s3, s4, NULL, NULL };
	CHECK(!forward_reg(false, data6, sizeof(data6), buf, &fr, &fl) && fr == data6);

	/* The 48-byte reply of libsec-ril requestSignalStrength: memset -1,
	 * then the GSM fields. It reaches libril as v10. */
	CHECK(sizeof(RIL_SignalStrength_v6) == 48);
	RIL_SignalStrength_v6 v6;
	memset(&v6, 0xff, sizeof(v6));
	v6.GW_SignalStrength.signalStrength = 17;
	v6.GW_SignalStrength.bitErrorRate = 99;
	RIL_SignalStrength_v10 w;
	forward_signal(&v6, sizeof(v6), &w, &fr, &fl);
	CHECK(libril_signal_ok(fr, fl));
	CHECK(fl == sizeof(w) && w.GW_SignalStrength.signalStrength == 17 && w.LTE_SignalStrength.timingAdvance == INT_MAX && w.TD_SCDMA_SignalStrength.rscp == INT_MAX);
	CHECK(w.LTE_SignalStrength.signalStrength == 99 && w.LTE_SignalStrength.rsrp == INT_MAX && w.LTE_SignalStrength.cqi == INT_MAX);
	CHECK(w.CDMA_SignalStrength.dbm == -1);

	RIL_SignalStrength_v5 v5;
	memset(&v5, 0, sizeof(v5));
	forward_signal(&v5, sizeof(v5), &w, &fr, &fl);
	CHECK(libril_signal_ok(fr, fl));

	/* Boot backoff: free tries, doubling, cap. */
	CHECK(secrilBootBackoff(0) == 0 && secrilBootBackoff(2) == 0);
	CHECK(secrilBootBackoff(3) == 30 && secrilBootBackoff(4) == 60 && secrilBootBackoff(7) == 480);
	CHECK(secrilBootBackoff(8) == 600 && secrilBootBackoff(1000) == 600);


	/* Boot count: clamp, and one reset per process whichever reporter wins. */
	CHECK(secrilClampBootCount(-5) == 0 && secrilClampBootCount(7) == 7);
	CHECK(secrilClampBootCount(5000) == SECRIL_BOOT_COUNT_MAX && secrilClampBootCount(INT_MAX) == SECRIL_BOOT_COUNT_MAX);
	{
		int confirmed = 0;

		CHECK(!secrilClaimAnswer(&confirmed, false));
		CHECK(secrilClaimAnswer(&confirmed, true));
		CHECK(!secrilClaimAnswer(&confirmed, true));
		secrilRearmAnswer(&confirmed);
		CHECK(secrilClaimAnswer(&confirmed, true));
	}
	{
		int round, wins_total = 0;

		for (round = 0; round < 2000; round++) {
			static int confirmed;
			std::atomic<int> wins(0), ready(0);
			auto claim = [&] {
				/* Both threads claim at once, so a non-atomic claim races. */
				ready++;
				while (ready < 2) {
				}
				wins += claim_under_test(&confirmed, true);
			};
			std::thread a(claim);
			std::thread b(claim);

			a.join();
			b.join();
			wins_total += wins == 1;
			secrilRearmAnswer(&confirmed);
		}
		CHECK(wins_total == 2000);
	}

	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	puts("secril-shim normalize: all checks pass");
	return 0;
}
