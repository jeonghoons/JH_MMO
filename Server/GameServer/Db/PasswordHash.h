#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

// 비밀번호 해시 (SV1, D-372): salt 16바이트 + PBKDF2-HMAC-SHA256 32바이트, Windows CNG(BCrypt).
// DB(User_Account)에는 salt·hash(소문자 16진 글자, char(32)·char(64))·반복 횟수만 둔다. 로그인 때는 받은 비밀번호로 같은 계산을 다시 해서 결과를 비교한다.
// 계산은 DB 스레드에서 한다(반복 1회라 계산 시간은 무시할 만함 — 아래 ITERATIONS).
// 같은 형식을 Server/Database/migrations/0012_*.py(기존 계정 일괄 전환)와 Server/Tests/Load/make_bot_accounts.py가 Python hashlib로 만든다.
namespace PasswordHash
{
	constexpr size_t SALT_BYTES = 16;
	constexpr size_t HASH_BYTES = 32;

	// 새 해시의 반복 횟수. 행마다 저장하므로 바꿔도 기존 계정은 그 행의 값으로 검증되고, 로그인에 성공하면 이 값으로 다시 저장된다(TryLogin).
	// 1회(D-374): 1만 회(1회 약 10ms)는 해시가 DB 스레드 4개를 붙잡아 로그인 처리량이 초당 약 1,600명 → 200명으로 떨어졌다(2026-12-17 측정).
	// 해시는 포트폴리오 주제가 아니므로 처리량을 지키고 평문 저장만 없앤다 — 유출 대비 강도는 거의 없음(알려진 한계, 현업 권장은 60만 회).
	// 일괄 전환 스크립트(migrations/0012_*.py)와 봇 계정 생성기가 이 줄에서 값을 읽는다 — 형식을 바꾸지 않는다.
	constexpr int32_t ITERATIONS = 1;
	constexpr int32_t MIN_ITERATIONS = 1;         // DB에서 읽은 값의 허용 범위(이상한 값이면 검증 실패로 본다)
	constexpr int32_t MAX_ITERATIONS = 10000000;

	struct Record
	{
		std::array<uint8_t, SALT_BYTES> salt{};
		std::array<uint8_t, HASH_BYTES> hash{};
		int32_t iterations = 0;
	};

	// PBKDF2-HMAC-SHA256. 실패하면 false.
	bool Derive(std::string_view password, const uint8_t* salt, size_t saltLen, int32_t iterations, uint8_t* out, size_t outLen);

	// 무작위 salt를 만들고 ITERATIONS로 해시한다. 실패하면 false.
	bool Make(std::string_view password, Record& out);

	// 받은 비밀번호가 저장된 기록과 맞는지. 비교는 상수 시간이다.
	// Error = 계산할 수 없음(반복 횟수 범위 밖·BCrypt 실패) — 틀린 비밀번호로 세지 않게 따로 돌려준다(SV1 사후 검토).
	enum class VerifyResult { Match, Mismatch, Error };
	VerifyResult Verify(std::string_view password, const Record& stored);

	// DB 열(16진 글자) ↔ 바이트. FromHex는 길이가 정확히 n*2이고 16진 글자만 있을 때만 true.
	std::string ToHex(const uint8_t* bytes, size_t n);
	bool FromHex(std::string_view hex, uint8_t* out, size_t n);
}
