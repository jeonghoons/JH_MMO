#pragma once
// 봇이 파일을 찾는 기준(CC4d, D-320) — 서버와 같게 작업 폴더가 아니라 exe 위치로 정한다.
//   exe = Server/Binaries/<구성>/DummyClient.exe → Server 루트 = exe 폴더의 두 단계 위
//   DataTable = <루트>/../Common/DataTable/, 맵 = <루트>/Data/Map/<레벨>/<레벨>_Geo.nav·_Logic.json, 기본 CSV 출력 = <루트>/Saved/
// 다른 PC용 봇 패키지(Tools/BotPack)처럼 exe를 따로 옮겨 쓸 때는 --data-dir·--nav-dir·--map·--out으로 준다.
#include <string>

namespace BotPaths
{
	// Server 루트(끝에 '/' 없음, 슬래시 구분)
	const std::string& ServerRoot();
}
