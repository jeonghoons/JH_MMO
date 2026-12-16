#pragma once
#include "pch.h"
#include <unordered_set>

// 몬스터 오브젝트 id 발급(SV6). 모든 방이 하나를 함께 쓴다(서버 전체에서 살아 있는 몬스터 id는 하나뿐).
// [begin, last]를 차례로 주고 끝에 닿으면 begin으로 돌아간다. 아직 쓰는 중인 id는 건너뛴다 —
// 아무도 잡지 않은 몬스터가 한 바퀴 뒤 새 몬스터와 같은 id를 받지 않게.
// 방마다 다른 잡 스레드에서 부르므로 잠금 하나로 지킨다. 스폰·제거 때만 부르니 틱 비용은 없다.
// Acquire로 받은 id는 월드에서 지울 때 반드시 Release한다(Room::RemoveMonster·Room::Close·NpcEnterRoom 실패) — 빠지면 그 id가 영영 쓰는 중으로 남는다.
class MonsterIdPool
{
public:
	MonsterIdPool(int begin, int last) : _begin(begin), _last(last), _next(begin) {}

	// 쓰는 중이 아닌 다음 id. 범위 전체가 쓰는 중이면 0(실제로는 4억 마리가 살아 있어야 함)
	int Acquire()
	{
		lock_guard<mutex> guard(_lock);
		const long long size = static_cast<long long>(_last) - _begin + 1;
		if (static_cast<long long>(_inUse.size()) >= size) return 0;
		for (;;)
		{
			const int id = _next;
			_next = (_next >= _last) ? _begin : _next + 1;
			if (_inUse.insert(id).second) return id;
		}
	}

	void Release(int id)
	{
		lock_guard<mutex> guard(_lock);
		_inUse.erase(id);
	}

	size_t InUseCount()
	{
		lock_guard<mutex> guard(_lock);
		return _inUse.size();
	}

private:
	const int _begin;
	const int _last;
	mutex _lock;
	int _next;
	unordered_set<int> _inUse;
};
