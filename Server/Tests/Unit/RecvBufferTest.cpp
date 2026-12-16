// 수신 버퍼(RecvBuffer) 단위 시험 (SV10).
// 세션이 쓰는 순서 그대로 부른다: WSARecv가 WritePos()에 채움 → OnWrite(받은 수) → ReadPos()부터 DataSize()만큼 처리 → OnRead(처리한 수) → CleanCheck().
// 정리(CleanCheck) 뒤의 계약: 남은 데이터는 그대로이고 버퍼 맨 앞으로 와 있다(FreeSize() == 버퍼 크기 - DataSize()).
#include "CorePch.h"	// gtest보다 먼저 — gtest가 Windows.h를 먼저 끌어오면 WinSock 1과 2 헤더가 겹친다
#include <deque>
#include <gtest/gtest.h>
#include "Network/RecvBuffer.h"

namespace
{
	constexpr int BUFFER_SIZE = 64;

	// 받은 것처럼 쓴다. 빈 자리보다 많이 쓰려 하면 시험 실패.
	void Write(RecvBuffer& buffer, const vector<BYTE>& bytes)
	{
		const int count = static_cast<int>(bytes.size());
		ASSERT_LE(count, buffer.FreeSize());
		if (count > 0)
			::memcpy(buffer.WritePos(), bytes.data(), bytes.size());
		ASSERT_TRUE(buffer.OnWrite(count));
	}

	// 아직 읽지 않은 데이터의 사본
	vector<BYTE> Unread(RecvBuffer& buffer)
	{
		if (buffer.DataSize() <= 0)
			return {};
		return vector<BYTE>(buffer.ReadPos(), buffer.ReadPos() + buffer.DataSize());
	}

	// first부터 1씩 커지는 바이트 count개
	vector<BYTE> Sequence(int first, int count)
	{
		vector<BYTE> bytes(count);
		for (int i = 0; i < count; i++)
			bytes[i] = static_cast<BYTE>(first + i);
		return bytes;
	}
}

// 조각 수신: 패킷 하나를 처리하고 다음 패킷의 앞부분만 남은 상태에서 정리
TEST(RecvBufferTest, CleanKeepsUnreadDataAfterPartialRead)
{
	RecvBuffer buffer(BUFFER_SIZE);
	Write(buffer, Sequence(1, 10));
	ASSERT_TRUE(buffer.OnRead(6));

	buffer.CleanCheck();

	EXPECT_EQ(buffer.DataSize(), 4);
	EXPECT_EQ(Unread(buffer), Sequence(7, 4));
	EXPECT_EQ(buffer.FreeSize(), BUFFER_SIZE - 4);

	// 이어서 받은 것은 남은 데이터 바로 뒤에 붙는다
	Write(buffer, Sequence(11, 3));
	EXPECT_EQ(buffer.DataSize(), 7);
	EXPECT_EQ(Unread(buffer), Sequence(7, 7));
}

// 남은 데이터가 이미 읽은 앞부분보다 길어 옮길 구간이 겹치는 경우
TEST(RecvBufferTest, CleanMovesOverlappingData)
{
	RecvBuffer buffer(BUFFER_SIZE);
	Write(buffer, Sequence(1, 40));
	ASSERT_TRUE(buffer.OnRead(4));

	buffer.CleanCheck();

	EXPECT_EQ(buffer.DataSize(), 36);
	EXPECT_EQ(Unread(buffer), Sequence(5, 36));
	EXPECT_EQ(buffer.FreeSize(), BUFFER_SIZE - 36);
}

TEST(RecvBufferTest, CleanAfterReadingAllResetsBuffer)
{
	RecvBuffer buffer(BUFFER_SIZE);
	Write(buffer, Sequence(1, 10));
	ASSERT_TRUE(buffer.OnRead(10));

	buffer.CleanCheck();

	EXPECT_EQ(buffer.DataSize(), 0);
	EXPECT_EQ(buffer.FreeSize(), BUFFER_SIZE);

	// 버퍼 전체를 다시 쓸 수 있다
	Write(buffer, Sequence(1, BUFFER_SIZE));
	EXPECT_EQ(Unread(buffer), Sequence(1, BUFFER_SIZE));
}

// 아무것도 처리하지 못한 상태(패킷 하나가 아직 다 오지 않음)에서 정리
TEST(RecvBufferTest, CleanAtReadPosZeroChangesNothing)
{
	RecvBuffer buffer(BUFFER_SIZE);
	Write(buffer, Sequence(1, 10));

	buffer.CleanCheck();

	EXPECT_EQ(buffer.DataSize(), 10);
	EXPECT_EQ(Unread(buffer), Sequence(1, 10));
	EXPECT_EQ(buffer.FreeSize(), BUFFER_SIZE - 10);
}

TEST(RecvBufferTest, OnWriteRejectsMoreThanFreeSize)
{
	RecvBuffer exact(BUFFER_SIZE);
	EXPECT_TRUE(exact.OnWrite(BUFFER_SIZE));
	EXPECT_EQ(exact.DataSize(), BUFFER_SIZE);
	EXPECT_EQ(exact.FreeSize(), 0);
	EXPECT_FALSE(exact.OnWrite(1));
	EXPECT_EQ(exact.DataSize(), BUFFER_SIZE);

	RecvBuffer over(BUFFER_SIZE);
	EXPECT_FALSE(over.OnWrite(BUFFER_SIZE + 1));
	EXPECT_EQ(over.DataSize(), 0);
	EXPECT_EQ(over.FreeSize(), BUFFER_SIZE);
}

TEST(RecvBufferTest, OnReadRejectsMoreThanDataSize)
{
	RecvBuffer buffer(BUFFER_SIZE);
	Write(buffer, Sequence(1, 5));

	EXPECT_FALSE(buffer.OnRead(6));
	EXPECT_EQ(buffer.DataSize(), 5);
	EXPECT_TRUE(buffer.OnRead(5));
	EXPECT_EQ(buffer.DataSize(), 0);
	EXPECT_FALSE(buffer.OnRead(1));
}

// 무작위 길이로 쓰고 읽고 정리하기를 되풀이하며 참조 모델(deque)과 비교한다. 시드는 고정이라 실패가 같은 단계에서 다시 나온다.
TEST(RecvBufferTest, RandomWriteReadMatchesReferenceModel)
{
	constexpr int STEPS = 2000;
	constexpr int MAX_WRITE = 24;

	RecvBuffer buffer(BUFFER_SIZE);
	deque<BYTE> model;
	mt19937 rng(20261216);
	BYTE nextByte = 0;

	for (int step = 0; step < STEPS; step++)
	{
		SCOPED_TRACE("step " + to_string(step));

		// 쓸 수 있는 만큼만 쓴다(세션도 FreeSize()만큼만 받는다)
		const int writeCount = uniform_int_distribution<int>(0, min(MAX_WRITE, buffer.FreeSize()))(rng);
		vector<BYTE> written(writeCount);
		for (BYTE& value : written)
			value = nextByte++;
		Write(buffer, written);
		model.insert(model.end(), written.begin(), written.end());
		ASSERT_EQ(buffer.DataSize(), static_cast<int>(model.size()));

		const int readCount = uniform_int_distribution<int>(0, buffer.DataSize())(rng);
		ASSERT_TRUE(buffer.OnRead(readCount));
		model.erase(model.begin(), model.begin() + readCount);

		buffer.CleanCheck();

		ASSERT_EQ(buffer.DataSize(), static_cast<int>(model.size()));
		ASSERT_EQ(Unread(buffer), vector<BYTE>(model.begin(), model.end()));
		ASSERT_EQ(buffer.FreeSize(), BUFFER_SIZE - static_cast<int>(model.size()));
	}
}
