# Server/ThirdParty — 소스로 함께 빌드하는 외부 라이브러리

| 폴더 | 라이브러리 | 라이선스 | 쓰는 곳 |
|---|---|---|---|
| `Detour/` | recastnavigation Detour | zlib (`Detour/LICENSE.txt`) | GameServer·DummyClient·NavGenerator |
| `Recast/` | recastnavigation Recast | zlib (`Recast/LICENSE.txt`) | NavGenerator |
| `Json/` | nlohmann/json 3.11.3 | MIT (`Json/LICENSE.MIT`) | GameServer·DummyClient·NavGenerator |

protobuf(+ Abseil·utf8_range)는 여기 두지 않고 vcpkg가 `Server/vcpkg.json` 버전대로 받습니다(protobuf는 BSD-3, Abseil은 Apache-2.0, utf8_range는 MIT이고 라이선스 파일은 `Server/vcpkg_installed/<트리플릿>/share/<포트>/copyright`).
