// 비밀번호 해시·계정 입력 규칙 단위 시험 (SV1, D-372).
#include "pch.h"	// GameServer pch(CorePch → Winsock 먼저). gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Db/PasswordHash.h"
#include "Game/Lobby/AccountRules.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <numeric>

namespace
{
	std::string Hex(const uint8_t* p, size_t n)
	{
		static const char* digits = "0123456789abcdef";
		std::string s;
		for (size_t i = 0; i < n; ++i) { s += digits[p[i] >> 4]; s += digits[p[i] & 0xF]; }
		return s;
	}

	std::string DeriveHex(std::string_view pw, const std::vector<uint8_t>& salt, int32_t iter)
	{
		uint8_t out[PasswordHash::HASH_BYTES] = {};
		EXPECT_TRUE(PasswordHash::Derive(pw, salt.data(), salt.size(), iter, out, sizeof(out)));
		return Hex(out, sizeof(out));
	}
}

// 알려진 값(RFC 7914 §11과 같은 PBKDF2-HMAC-SHA256 입력, dkLen 32)
TEST(PasswordHashTest, KnownVectors)
{
	const std::vector<uint8_t> salt = { 's', 'a', 'l', 't' };
	EXPECT_EQ(DeriveHex("password", salt, 1), "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
	EXPECT_EQ(DeriveHex("password", salt, 4096), "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
}

// Python hashlib.pbkdf2_hmac('sha256', b'1234', bytes(range(16)), 20000, 32)와 같아야 한다 —
// 일괄 전환 스크립트(hash_passwords.py)·봇 계정 스크립트가 만든 해시를 서버가 검증할 수 있는지.
TEST(PasswordHashTest, MatchesPythonHashlib)
{
	std::vector<uint8_t> salt(16);
	std::iota(salt.begin(), salt.end(), uint8_t{ 0 });
	EXPECT_EQ(DeriveHex("1234", salt, 20000), "dfada071ff247e6bec37736dbed1ba93a58af89aa081176a1a026cac038223be");
}

TEST(PasswordHashTest, MakeThenVerify)
{
	PasswordHash::Record a, b;
	ASSERT_TRUE(PasswordHash::Make("1234", a));
	ASSERT_TRUE(PasswordHash::Make("1234", b));
	EXPECT_EQ(a.iterations, PasswordHash::ITERATIONS);
	EXPECT_NE(a.salt, b.salt);      // 계정마다 salt가 달라
	EXPECT_NE(a.hash, b.hash);      // 같은 비밀번호도 해시가 다르다

	using V = PasswordHash::VerifyResult;
	EXPECT_EQ(PasswordHash::Verify("1234", a), V::Match);
	EXPECT_EQ(PasswordHash::Verify("1235", a), V::Mismatch);
	EXPECT_EQ(PasswordHash::Verify("", a), V::Mismatch);
	EXPECT_EQ(PasswordHash::Verify("12345", a), V::Mismatch);
}

TEST(PasswordHashTest, RejectsBadIterations)
{
	PasswordHash::Record r;
	ASSERT_TRUE(PasswordHash::Make("1234", r));
	PasswordHash::Record bad = r;
	// 계산할 수 없는 기록은 틀림이 아니라 오류(실패 잠금에 세지 않음)
	bad.iterations = 0;
	EXPECT_EQ(PasswordHash::Verify("1234", bad), PasswordHash::VerifyResult::Error);
	bad.iterations = PasswordHash::MAX_ITERATIONS + 1;
	EXPECT_EQ(PasswordHash::Verify("1234", bad), PasswordHash::VerifyResult::Error);
}

// D-374 전에 1만 회로 저장된 계정도 그 행의 반복 횟수로 검증된다(로그인 성공 뒤 TryLogin이 새 횟수로 다시 저장)
TEST(PasswordHashTest, OldIterationRecordStillVerifies)
{
	PasswordHash::Record old;
	for (size_t i = 0; i < old.salt.size(); ++i) old.salt[i] = static_cast<uint8_t>(i);
	old.iterations = 10000;
	ASSERT_TRUE(PasswordHash::Derive("1234", old.salt.data(), old.salt.size(), old.iterations, old.hash.data(), old.hash.size()));
	EXPECT_EQ(PasswordHash::Verify("1234", old), PasswordHash::VerifyResult::Match);
	EXPECT_EQ(PasswordHash::Verify("12345", old), PasswordHash::VerifyResult::Mismatch);
	EXPECT_EQ(PasswordHash::ITERATIONS, 1);
}

// 반복 횟수별 1회 시간(측정용, 기본 실행 제외): ServerUnitTests.exe --gtest_also_run_disabled_tests --gtest_filter=*Timing*
TEST(PasswordHashTest, DISABLED_Timing)
{
	const std::vector<uint8_t> salt(16, 7);
	for (const int32_t iter : { 1, 1000, 10000, 20000, 30000, 50000, 100000, 600000 })
	{
		uint8_t out[PasswordHash::HASH_BYTES];
		const int reps = iter >= 100000 ? 5 : 20;
		const auto t0 = std::chrono::steady_clock::now();
		for (int i = 0; i < reps; ++i)
			ASSERT_TRUE(PasswordHash::Derive("1234", salt.data(), salt.size(), iter, out, sizeof(out)));
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / reps;
		std::printf("[timing] PBKDF2-SHA256 %d회: %.2f ms\n", iter, ms);
	}
}

TEST(AccountRulesTest, LoginIdBoundaries)
{
	using AccountRules::IsValidLoginId;
	EXPECT_FALSE(IsValidLoginId("abc", 4, 16));
	EXPECT_TRUE(IsValidLoginId("abcd", 4, 16));
	EXPECT_TRUE(IsValidLoginId("Test_1234567890a", 4, 16));       // 16자
	EXPECT_FALSE(IsValidLoginId("Test_1234567890ab", 4, 16));     // 17자
	EXPECT_FALSE(IsValidLoginId("", 4, 16));
	EXPECT_FALSE(IsValidLoginId("ab cd", 4, 16));
	EXPECT_FALSE(IsValidLoginId("ab-cd", 4, 16));
	EXPECT_FALSE(IsValidLoginId("abc'--", 4, 16));
	EXPECT_FALSE(IsValidLoginId("\xEC\x95\x84\xEC\x9D\xB4\xEB\x94\x94", 4, 16));   // "아이디"(UTF-8)
	EXPECT_FALSE(IsValidLoginId(std::string("ab\0cd", 5), 4, 16));                  // 중간 NUL
	EXPECT_TRUE(IsValidLoginId("bot_0", 4, 16));
	EXPECT_TRUE(IsValidLoginId("dummy", 4, 16));
}

TEST(AccountRulesTest, PasswordBoundaries)
{
	using AccountRules::IsValidPassword;
	EXPECT_FALSE(IsValidPassword("123", 4, 20));
	EXPECT_TRUE(IsValidPassword("1234", 4, 20));
	EXPECT_TRUE(IsValidPassword("12345678901234567890", 4, 20));   // 20자
	EXPECT_FALSE(IsValidPassword("123456789012345678901", 4, 20)); // 21자
	EXPECT_TRUE(IsValidPassword("a b~!@#$%^&*()", 4, 20));         // 공백·기호 허용
	EXPECT_FALSE(IsValidPassword("abc\t", 4, 20));                  // 제어 문자
	EXPECT_FALSE(IsValidPassword("abc\x7F", 4, 20));
	EXPECT_FALSE(IsValidPassword("\xEB\xB9\x84\xEB\xB2\x88", 4, 20));   // 한글
	EXPECT_FALSE(IsValidPassword(std::string("12\0" "34", 5), 4, 20));
	EXPECT_FALSE(IsValidPassword(std::string(200, 'a'), 4, 20));
}

TEST(AccountRulesTest, AccountKeyIgnoresCase)
{
	EXPECT_EQ(AccountRules::AccountKey("Test1"), "test1");
	EXPECT_EQ(AccountRules::AccountKey("TEST1"), AccountRules::AccountKey("test1"));
	EXPECT_EQ(AccountRules::AccountKey("bot_0"), "bot_0");
}

// ---- 로그인 진행·실패 잠금 표 (LoginGuardTable) ----
namespace
{
	constexpr int LIMIT = 5;
	constexpr uint64_t LOCK_MS = 30000;
	using Begin = LoginGuardTable::BeginResult;
	using Outcome = LoginGuardTable::Outcome;
}

// 다섯 번째 틀림은 WRONG_PASSWORD 응답 그대로이고 그때부터 잠긴다. 잠긴 동안은 Locked, 시간이 지나면 다시 1회부터.
TEST(LoginGuardTest, LocksAfterLimitAndUnlocksLater)
{
	LoginGuardTable t;
	uint64_t now = 1000, a = 0;
	for (int i = 0; i < LIMIT; ++i)
	{
		ASSERT_EQ(t.TryBegin("test1", now, a), Begin::Ok) << i;
		EXPECT_TRUE(t.Finish("test1", a, Outcome::WrongPassword, now, LIMIT, LOCK_MS));
		EXPECT_EQ(t.IsLocked("test1", now), i == LIMIT - 1);
	}
	EXPECT_EQ(t.TryBegin("test1", now + LOCK_MS - 1, a), Begin::Locked);
	ASSERT_EQ(t.TryBegin("test1", now + LOCK_MS, a), Begin::Ok);
	// 잠금이 풀린 뒤 한 번 틀려도 바로 잠기지 않는다(처음부터 다시 셈)
	EXPECT_TRUE(t.Finish("test1", a, Outcome::WrongPassword, now + LOCK_MS, LIMIT, LOCK_MS));
	EXPECT_FALSE(t.IsLocked("test1", now + LOCK_MS));
}

// 맞으면 실패 횟수가 지워진다.
TEST(LoginGuardTest, SuccessResetsFailures)
{
	LoginGuardTable t;
	uint64_t a = 0;
	for (int i = 0; i < LIMIT - 1; ++i)
	{
		ASSERT_EQ(t.TryBegin("k", 0, a), Begin::Ok);
		t.Finish("k", a, Outcome::WrongPassword, 0, LIMIT, LOCK_MS);
	}
	ASSERT_EQ(t.TryBegin("k", 0, a), Begin::Ok);
	t.Finish("k", a, Outcome::Success, 0, LIMIT, LOCK_MS);
	EXPECT_EQ(t.Size(), 0u);
	ASSERT_EQ(t.TryBegin("k", 0, a), Begin::Ok);
	t.Finish("k", a, Outcome::WrongPassword, 0, LIMIT, LOCK_MS);
	EXPECT_FALSE(t.IsLocked("k", 0));
}

// 같은 계정은 한 번에 1건: 진행 중이면 Busy, 다른 계정은 상관없음.
TEST(LoginGuardTest, OneAttemptPerAccount)
{
	LoginGuardTable t;
	uint64_t a1 = 0, a2 = 0, b = 0;
	ASSERT_EQ(t.TryBegin("k", 0, a1), Begin::Ok);
	EXPECT_EQ(t.TryBegin("k", 0, a2), Begin::Busy);
	EXPECT_EQ(t.TryBegin("other", 0, b), Begin::Ok);
	t.Finish("k", a1, Outcome::Other, 0, LIMIT, LOCK_MS);
	EXPECT_EQ(t.TryBegin("k", 0, a2), Begin::Ok);
	EXPECT_NE(a1, a2);
}

// 늦게 온 옛 결과(시도 번호가 다름)는 새 시도의 진행 표시·실패 횟수를 건드리지 않는다.
TEST(LoginGuardTest, StaleFinishIgnored)
{
	LoginGuardTable t;
	uint64_t old = 0, cur = 0;
	ASSERT_EQ(t.TryBegin("k", 0, old), Begin::Ok);
	t.Finish("k", old, Outcome::Other, 0, LIMIT, LOCK_MS);     // 항목이 지워진다
	ASSERT_EQ(t.TryBegin("k", 0, cur), Begin::Ok);            // 다시 만들어진 항목
	EXPECT_FALSE(t.Finish("k", old, Outcome::WrongPassword, 0, LIMIT, LOCK_MS));
	EXPECT_EQ(t.TryBegin("k", 0, old), Begin::Busy);          // 새 시도가 아직 진행 중
	EXPECT_TRUE(t.Finish("k", cur, Outcome::WrongPassword, 0, LIMIT, LOCK_MS));
	EXPECT_FALSE(t.Finish("k", cur, Outcome::WrongPassword, 0, LIMIT, LOCK_MS));   // 같은 결과 두 번은 한 번만 셈
	EXPECT_FALSE(t.Finish("k", 0, Outcome::WrongPassword, 0, LIMIT, LOCK_MS));     // 더미(시도 0)는 표를 건드리지 않음
}

// 없는 ID·서버 오류(Other)는 진행 표시만 풀고 표에 남지 않는다(표가 무한히 자라지 않음). 실패 기록이 있으면 남긴다.
TEST(LoginGuardTest, OtherOutcomeKeepsTableSmall)
{
	LoginGuardTable t;
	uint64_t a = 0;
	for (int i = 0; i < 100; ++i)
	{
		const std::string key = "nobody" + std::to_string(i);
		ASSERT_EQ(t.TryBegin(key, 0, a), Begin::Ok);
		t.Finish(key, a, Outcome::Other, 0, LIMIT, LOCK_MS);
	}
	EXPECT_EQ(t.Size(), 0u);

	ASSERT_EQ(t.TryBegin("k", 0, a), Begin::Ok);
	t.Finish("k", a, Outcome::WrongPassword, 0, LIMIT, LOCK_MS);
	ASSERT_EQ(t.TryBegin("k", 0, a), Begin::Ok);
	t.Finish("k", a, Outcome::Other, 0, LIMIT, LOCK_MS);        // 서버 오류: 실패 횟수 보존
	EXPECT_EQ(t.Size(), 1u);
	for (int i = 0; i < LIMIT - 1; ++i)
	{
		ASSERT_EQ(t.TryBegin("k", 0, a), Begin::Ok);
		t.Finish("k", a, Outcome::WrongPassword, 0, LIMIT, LOCK_MS);
	}
	EXPECT_TRUE(t.IsLocked("k", 0));
}

// 16진 변환: 앞바이트 00도 그대로, 길이·글자가 틀리면 거부.
TEST(PasswordHashTest, HexRoundTrip)
{
	const uint8_t bytes[4] = { 0x00, 0x0f, 0xa0, 0xff };
	EXPECT_EQ(PasswordHash::ToHex(bytes, 4), "000fa0ff");
	uint8_t out[4] = {};
	ASSERT_TRUE(PasswordHash::FromHex("000fa0ff", out, 4));
	EXPECT_EQ(0, memcmp(out, bytes, 4));
	EXPECT_FALSE(PasswordHash::FromHex("000fa0f", out, 4));
	EXPECT_FALSE(PasswordHash::FromHex("000fa0ffaa", out, 4));
	EXPECT_FALSE(PasswordHash::FromHex("000fa0fg", out, 4));
	EXPECT_FALSE(PasswordHash::FromHex("000fa0f ", out, 4));    // char 열 공백 채움
}

// 앞뒤 공백이 있는 비밀번호도 바이트 그대로(Python hashlib.pbkdf2_hmac('sha256', b' 12 34 ', bytes(16), 10000, 32))
TEST(PasswordHashTest, SpacesKeptAsBytes)
{
	const std::vector<uint8_t> salt(16, 0);
	EXPECT_EQ(DeriveHex(" 12 34 ", salt, 10000), "4f037afc4890c586380a0f4a5205892f32cd58174fd729cde4c2d6104f7b911b");
}
