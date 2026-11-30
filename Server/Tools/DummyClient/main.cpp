// DummyClient — 봇 N명을 서버에 붙이는 시험 클라이언트(CC4b, D-319: 옛 BotEngine·LoadTest·DummyClient를 하나로 합침).
//   기본          : 창 없는 부하 모드(옛 LoadTest.exe) — 5초마다 CSV(--out, 기본 loadtest_<시각>.csv)·콘솔, 끝에 .summary.csv와 [summary]
//   --view        : 창 모드(옛 DummyClient.exe) — 봇·몬스터를 위에서 본 화면(시연용), --duration·--out은 쓰지 않고 창을 닫을 때까지
// 나머지 인자는 두 모드가 같다(BotEngine::ParseArgs, --help).
#include <cstring>
#include <vector>

#include "Bot/BotEngine.h"

int RunHeadless();   // Stats/LoadReport.cpp
int RunView();       // Viewer/ViewerApp.cpp

int main(int argc, char** argv)
{
	// --view는 여기서 떼고 나머지만 봇 엔진에 넘긴다(인자 해석은 두 모드가 같게)
	bool view = false;
	std::vector<char*> args;
	for (int i = 0; i < argc; ++i)
	{
		if (i > 0 && std::strcmp(argv[i], "--view") == 0) { view = true; continue; }
		args.push_back(argv[i]);
	}
	if (!BotEngine::ParseArgs(static_cast<int>(args.size()), args.data())) return 1;
	return view ? RunView() : RunHeadless();
}
