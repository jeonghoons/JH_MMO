# Common/DataTable

서버와 UE 클라이언트가 쓰는 데이터 표의 **단일 진실 공급원**입니다. `<Table>.csv`가 기준 파일입니다.

- 고치는 방법, 표마다 읽는 쪽과 수치 원본, 열의 뜻은 [Docs/Design/DataTables.md](../../Docs/Design/DataTables.md)에 있습니다.
- `DT_*`를 다시 임포트하는 절차는 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#데이터-표)에 있습니다. 에디터에서 DataTable을 CSV로 내보내 덮어쓰지 않습니다. 서버가 읽지 못해 시작이 중단됩니다.
