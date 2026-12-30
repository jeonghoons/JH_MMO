#include "CorePch.h"
#include "Db/DbConnection.h"

DbConnection::~DbConnection()
{
	Close();
}

// 해제 순서: STMT → 연결 끊기 → DBC (ENV는 풀이 마지막에 푼다).
void DbConnection::Close()
{
	if (_statement != SQL_NULL_HANDLE)
	{
		::SQLFreeHandle(SQL_HANDLE_STMT, _statement);
		_statement = SQL_NULL_HANDLE;
	}

	if (_connection != SQL_NULL_HANDLE)
	{
		if (_connected)
			::SQLDisconnect(_connection);
		::SQLFreeHandle(SQL_HANDLE_DBC, _connection);
		_connection = SQL_NULL_HANDLE;
	}
	_connected = false;
}

bool DbConnection::Connect(SQLHENV henv, const WCHAR* connectionPath)
{
	if (::SQLAllocHandle(SQL_HANDLE_DBC, henv, &_connection) != SQL_SUCCESS)
	{
		LogDiag(SQL_HANDLE_ENV, henv, true);
		_connection = SQL_NULL_HANDLE;
		return false;
	}

	// 입력 버퍼는 const가 아니므로 사본을 넘긴다(길이 제한 없음 — 예전 MAX_PATH 버퍼는 긴 문자열에서 강제 종료됨).
	wstring connectionString(connectionPath);

	SQLRETURN ret = ::SQLDriverConnectW(_connection, NULL,
		connectionString.data(), SQL_NTS,
		nullptr, 0, nullptr,
		SQL_DRIVER_NOPROMPT
	);

	if (ret != SQL_SUCCESS && ret != SQL_SUCCESS_WITH_INFO)
	{
		LogDiag(SQL_HANDLE_DBC, _connection, true);
		Close();
		return false;
	}
	_connected = true;

	if (::SQLAllocHandle(SQL_HANDLE_STMT, _connection, &_statement) != SQL_SUCCESS)
	{
		LogDiag(SQL_HANDLE_DBC, _connection, true);
		_statement = SQL_NULL_HANDLE;
		Close();
		return false;
	}

	return true;
}

bool DbConnection::Execute(const WCHAR* query)
{
	SQLRETURN ret = ::SQLExecDirectW(_statement, (SQLWCHAR*)query, SQL_NTSL);
	if (ret == SQL_SUCCESS || ret == SQL_SUCCESS_WITH_INFO)
		return true;


	HandleError(ret);
	return false;
}

FetchResult DbConnection::Fetch()
{
	SQLRETURN ret = ::SQLFetch(_statement);

	switch (ret)
	{
	case SQL_SUCCESS:
	case SQL_SUCCESS_WITH_INFO:
		return FetchResult::Row;

	case SQL_NO_DATA:
		return FetchResult::End;

	case SQL_ERROR:
	default:
		HandleError(ret);
		return FetchResult::Error;
	}
}

void DbConnection::Unbind()
{
	::SQLFreeStmt(_statement, SQL_UNBIND);
	::SQLFreeStmt(_statement, SQL_RESET_PARAMS);
	::SQLFreeStmt(_statement, SQL_CLOSE);
}

bool DbConnection::BindParam(int paramIndex, int* value, SQLLEN* index)
{
	return BindParam(paramIndex, SQL_C_LONG, SQL_INTEGER, sizeof(int), value, index);
}

bool DbConnection::BindParam(int paramIndex, int64_t* value, SQLLEN* index)
{
	return BindParam(paramIndex, SQL_C_SBIGINT, SQL_BIGINT, sizeof(int64_t), value, index);
}

bool DbConnection::BindParam(int paramIndex, float* value, SQLLEN* index)
{
	return BindParam(paramIndex, SQL_C_FLOAT, SQL_REAL, sizeof(float), value, index);
}

bool DbConnection::BindParam(int paramIndex, const WCHAR* str, SQLLEN* index)
{
	SQLULEN size = static_cast<SQLULEN>((::wcslen(str) + 1) * sizeof(WCHAR));
	*index = SQL_NTSL;

	if (size > 4000)
		return BindParam(paramIndex, SQL_C_WCHAR, SQL_WLONGVARCHAR, size, (SQLPOINTER)str, index);
	else
		return BindParam(paramIndex, SQL_C_WCHAR, SQL_WVARCHAR, size, (SQLPOINTER)str, index);
}

bool DbConnection::BindParam(int paramIndex, const WCHAR* str, int maxChars, SQLLEN* index)
{
	*index = SQL_NTSL;
	return BindParam(paramIndex, SQL_C_WCHAR, SQL_WVARCHAR, static_cast<SQLULEN>(maxChars), (SQLPOINTER)str, index);
}

bool DbConnection::BindCol(int columnIndex, int* value, SQLLEN* index)
{
	return BindCol(columnIndex, SQL_C_LONG, sizeof(int), value, index);
}

bool DbConnection::BindCol(int columnIndex, int64_t* value, SQLLEN* index)
{
	return BindCol(columnIndex, SQL_C_SBIGINT, sizeof(int64_t), value, index);
}

bool DbConnection::BindCol(int columnIndex, float* value, SQLLEN* index)
{
	return BindCol(columnIndex, SQL_C_FLOAT, sizeof(float), value, index);
}

bool DbConnection::BindCol(int columnIndex, WCHAR* str, int size, SQLLEN* index)
{
	return BindCol(columnIndex, SQL_C_WCHAR, size, str, index);
}

bool DbConnection::BindParam(SQLUSMALLINT paramIndex, SQLSMALLINT cType, SQLSMALLINT sqlType, SQLULEN len, SQLPOINTER ptr, SQLLEN* index)
{
	SQLRETURN ret = ::SQLBindParameter(_statement, paramIndex, SQL_PARAM_INPUT, cType, sqlType, len, 0, ptr, 0, index);
	if (ret != SQL_SUCCESS && ret != SQL_SUCCESS_WITH_INFO)
	{
		HandleError(ret);
		return false;
	}

	return true;
}

bool DbConnection::BindCol(SQLUSMALLINT columnIndex, SQLSMALLINT cType, SQLULEN len, SQLPOINTER value, SQLLEN* index)
{
	SQLRETURN ret = ::SQLBindCol(_statement, columnIndex, cType, value, len, index);
	if (ret != SQL_SUCCESS && ret != SQL_SUCCESS_WITH_INFO)
	{
		HandleError(ret);
		return false;
	}

	return true;
}

void DbConnection::HandleError(SQLRETURN ret)
{
	LogDiag(SQL_HANDLE_STMT, _statement, false);
}

// 핸들의 진단 레코드를 모두 로그로 남긴다(연결 단계 오류는 DBC·ENV 핸들에 있음).
void DbConnection::LogDiag(SQLSMALLINT handleType, SQLHANDLE handle, bool isError)
{
	if (handle == SQL_NULL_HANDLE)
		return;

	SQLWCHAR sqlState[6]{};
	SQLINTEGER nativeErr = 0;
	SQLWCHAR errMsg[SQL_MAX_MESSAGE_LENGTH]{};
	SQLSMALLINT msgLen = 0;

	for (SQLSMALLINT index = 1; ; ++index)
	{
		SQLRETURN errorRet = ::SQLGetDiagRecW(handleType, handle, index,
			sqlState, &nativeErr, errMsg, _countof(errMsg), &msgLen);

		if (errorRet != SQL_SUCCESS && errorRet != SQL_SUCCESS_WITH_INFO)
			break;

		if (isError)
			LOG_ERROR("DB", "ODBC [{}] {}", Utils::WStringToUTF8(reinterpret_cast<WCHAR*>(sqlState)), Utils::WStringToUTF8(reinterpret_cast<WCHAR*>(errMsg)));
		else
			LOG_WARN("DB", "ODBC {}", Utils::WStringToUTF8(reinterpret_cast<WCHAR*>(errMsg)));
	}
}
