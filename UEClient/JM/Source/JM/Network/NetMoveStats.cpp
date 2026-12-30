#include "Network/NetMoveStats.h"
#include "HAL/PlatformTime.h"

FNetMoveStats& FNetMoveStats::Get()
{
	static FNetMoveStats Instance;
	return Instance;
}

void FNetMoveStats::AddFrame(float SpeedRatio)
{
	if (StartTime == 0.0) StartTime = FPlatformTime::Seconds();
	++RatioCounts[FMath::Clamp(FMath::RoundToInt32(SpeedRatio * 100.f), 0, RatioBuckets - 1)];
	++Frames;
	RatioMax = FMath::Max(RatioMax, SpeedRatio);
	if (SpeedRatio > 1.2f) ++OverCount;
}

void FNetMoveStats::AddPacketError(float ErrorCm)
{
	if (StartTime == 0.0) StartTime = FPlatformTime::Seconds();
	ErrorSum += ErrorCm;
	ErrorMax = FMath::Max(ErrorMax, ErrorCm);
	++ErrorCount;
}

float FNetMoveStats::RatioPercentile(double P) const
{
	const int64 Rank = static_cast<int64>(P * (Frames - 1));
	int64 Seen = 0;
	for (int32 Bucket = 0; Bucket < RatioBuckets; ++Bucket)
	{
		Seen += RatioCounts[Bucket];
		if (Seen > Rank) return Bucket / 100.f;
	}
	return 0.f;
}

FString FNetMoveStats::Report(bool bReset)
{
	const double Elapsed = StartTime > 0.0 ? FPlatformTime::Seconds() - StartTime : 0.0;
	const FString Out = FString::Printf(
		TEXT("NetMoveStats %.0fs: frames=%lld speedRatio p50/p99/max=%.2f/%.2f/%.2f over1.2=%.2f%% | packetErr avg/max=%.1f/%.1fcm n=%lld | snaps=%lld | mySends=%lld (%.1f/s)"),
		Elapsed, Frames, RatioPercentile(0.5), RatioPercentile(0.99), RatioMax,
		Frames ? 100.0 * OverCount / Frames : 0.0,
		ErrorCount ? ErrorSum / ErrorCount : 0.0, ErrorMax, ErrorCount, Snaps, Sends, Elapsed > 0.0 ? Sends / Elapsed : 0.0);

	if (bReset) *this = FNetMoveStats();
	return Out;
}
