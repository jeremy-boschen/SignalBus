// Copyright Epic Games, Inc. All Rights Reserved.

#include "SignalBusTestPayloadTypes.h"

std::atomic<int32> FSignalBusDestructorProbePayload::LiveCount(0);
std::atomic<int32> FSignalBusDestructorProbePayload::DestructCount(0);

FSignalBusDestructorProbePayload::FSignalBusDestructorProbePayload()
{
	++LiveCount;
}

FSignalBusDestructorProbePayload::FSignalBusDestructorProbePayload(const FSignalBusDestructorProbePayload& Other)
	: Marker(Other.Marker)
	, Values(Other.Values)
{
	++LiveCount;
}

FSignalBusDestructorProbePayload::~FSignalBusDestructorProbePayload()
{
	++DestructCount;
	--LiveCount;
}

void FSignalBusDestructorProbePayload::ResetCounters()
{
	LiveCount = 0;
	DestructCount = 0;
}

int32 FSignalBusDestructorProbePayload::GetLiveCount()
{
	return LiveCount.load();
}

int32 FSignalBusDestructorProbePayload::GetDestructCount()
{
	return DestructCount.load();
}
