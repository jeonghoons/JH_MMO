#include "CorePch.h"
#include "DB/DBConnectionPool.h"

DBConnectionPool::DBConnectionPool()
{
}

DBConnectionPool::~DBConnectionPool()
{
	Clear();
}

// 연결을 모두 끊고 지운 뒤 ENV를 푼다(ENV를 먼저 풀면 남은 연결의 해제가 실패한다).
void DBConnectionPool::Clear()
{
	lock_guard<mutex> lock(_mutex);

	while (_connectionQueue.empty() == false) {
		delete _connectionQueue.front();
		_connectionQueue.pop();
	}

	if (_enviroment != SQL_NULL_HANDLE) {
		::SQLFreeHandle(SQL_HANDLE_ENV, _enviroment);
		_enviroment = SQL_NULL_HANDLE;
	}
}

// 하나라도 실패하면 이미 연 연결과 ENV를 모두 정리하고 false.
bool DBConnectionPool::Connect(int connectionCount, const WCHAR* connectionPath)
{
	if (::SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &_enviroment) != SQL_SUCCESS)
	{
		LOG_ERROR("DB", "ODBC 환경 핸들을 만들지 못했습니다.");
		_enviroment = SQL_NULL_HANDLE;
		return false;
	}

	if (::SQLSetEnvAttr(_enviroment, SQL_ATTR_ODBC_VERSION, reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3), 0) != SQL_SUCCESS)
	{
		LOG_ERROR("DB", "ODBC 버전(3)을 설정하지 못했습니다.");
		Clear();
		return false;
	}

	for (int i = 0; i < connectionCount; ++i) {
		auto conn = make_unique<DBConnection>();
		if (false == conn->Connect(_enviroment, connectionPath))
		{
			LOG_ERROR("DB", "DB 연결 {}/{}번째에서 실패했습니다.", i + 1, connectionCount);
			Clear();
			return false;
		}
		_connectionQueue.push(conn.release());
	}

	return true;
}

DBConnection* DBConnectionPool::Pop()
{
	lock_guard<mutex> lock(_mutex);

	if (_connectionQueue.empty())
		return nullptr;

	DBConnection* conn = _connectionQueue.front();
	_connectionQueue.pop();
	return conn;
}

void DBConnectionPool::Push(DBConnection* connection)
{
	lock_guard<mutex> lock(_mutex);
	_connectionQueue.push(connection);
}
