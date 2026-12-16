#include "pch.h"
#include "Db/PasswordHash.h"

#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace PasswordHash
{
	bool Derive(std::string_view password, const uint8_t* salt, size_t saltLen, int32_t iterations, uint8_t* out, size_t outLen)
	{
		if (iterations <= 0) return false;
		// 가상 핸들(Windows 10 이상)은 여러 스레드가 함께 써도 된다 — 공급자를 열고 닫지 않는다.
		const NTSTATUS status = ::BCryptDeriveKeyPBKDF2(BCRYPT_HMAC_SHA256_ALG_HANDLE,
			reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())), static_cast<ULONG>(password.size()),
			const_cast<PUCHAR>(salt), static_cast<ULONG>(saltLen),
			static_cast<ULONGLONG>(iterations), out, static_cast<ULONG>(outLen), 0);
		return BCRYPT_SUCCESS(status);
	}

	bool Make(std::string_view password, Record& out)
	{
		if (!BCRYPT_SUCCESS(::BCryptGenRandom(nullptr, out.salt.data(), static_cast<ULONG>(out.salt.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
			return false;
		out.iterations = ITERATIONS;
		return Derive(password, out.salt.data(), out.salt.size(), out.iterations, out.hash.data(), out.hash.size());
	}

	VerifyResult Verify(std::string_view password, const Record& stored)
	{
		if (stored.iterations < MIN_ITERATIONS || stored.iterations > MAX_ITERATIONS) return VerifyResult::Error;

		std::array<uint8_t, HASH_BYTES> computed{};
		if (!Derive(password, stored.salt.data(), stored.salt.size(), stored.iterations, computed.data(), computed.size()))
			return VerifyResult::Error;

		// 상수 시간 비교: 앞에서 몇 바이트가 맞았는지가 응답 시간으로 드러나지 않게 끝까지 본다.
		uint8_t diff = 0;
		for (size_t i = 0; i < HASH_BYTES; ++i)
			diff |= static_cast<uint8_t>(computed[i] ^ stored.hash[i]);
		return diff == 0 ? VerifyResult::Match : VerifyResult::Mismatch;
	}

	std::string ToHex(const uint8_t* bytes, size_t n)
	{
		static const char* digits = "0123456789abcdef";
		std::string s;
		s.reserve(n * 2);
		for (size_t i = 0; i < n; ++i)
		{
			s += digits[bytes[i] >> 4];
			s += digits[bytes[i] & 0xF];
		}
		return s;
	}

	bool FromHex(std::string_view hex, uint8_t* out, size_t n)
	{
		if (hex.size() != n * 2) return false;
		auto nibble = [](char c) -> int {
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return c - 'a' + 10;
			if (c >= 'A' && c <= 'F') return c - 'A' + 10;
			return -1;
		};
		for (size_t i = 0; i < n; ++i)
		{
			const int hi = nibble(hex[i * 2]), lo = nibble(hex[i * 2 + 1]);
			if (hi < 0 || lo < 0) return false;
			out[i] = static_cast<uint8_t>((hi << 4) | lo);
		}
		return true;
	}
}
