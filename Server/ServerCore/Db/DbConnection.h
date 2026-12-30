#pragma once


// 한 행 읽기의 결과. 끝(End)과 읽기 오류(Error)를 나누지 않으면 일부만 읽은 결과를 전부 읽은 것으로 쓰게 된다.
enum class FetchResult { Row, End, Error };

class DbConnection
{
public:
	DbConnection() = default;
	~DbConnection();
	DbConnection(const DbConnection&) = delete;
	DbConnection& operator=(const DbConnection&) = delete;

	// 실패하면 ODBC 진단 메시지를 ERROR로 남기고 잡았던 핸들을 모두 푼다.
	bool			Connect(SQLHENV henv, const WCHAR* connectionPath);
	void			Close();

	bool			Execute(const WCHAR* query);
	FetchResult		Fetch();
	void			Unbind();


public:
	bool			BindParam(int paramIndex, int* value, SQLLEN* index);
	bool			BindParam(int paramIndex, int64_t* value, SQLLEN* index);
	bool			BindParam(int paramIndex, float* value, SQLLEN* index);
	bool			BindParam(int paramIndex, const WCHAR* str, SQLLEN* index);
	// 길이가 매번 다른 문자열용: 크기를 maxChars(4000 이하)로 고정한다. 위 함수는 길이마다 크기가 달라져 같은 쿼리의 실행 계획이 길이별로 따로 생긴다
	bool			BindParam(int paramIndex, const WCHAR* str, int maxChars, SQLLEN* index);


	bool			BindCol(int columnIndex, int* value, SQLLEN* index);
	bool			BindCol(int columnIndex, int64_t* value, SQLLEN* index);
	bool			BindCol(int columnIndex, float* value, SQLLEN* index);
	bool			BindCol(int columnIndex, WCHAR* str, int size, SQLLEN* index);

private:
	bool			BindParam(SQLUSMALLINT paramIndex, SQLSMALLINT cType, SQLSMALLINT sqlType, SQLULEN len, SQLPOINTER ptr, SQLLEN* index);
	bool			BindCol(SQLUSMALLINT columnIndex, SQLSMALLINT cType, SQLULEN len, SQLPOINTER value, SQLLEN* index);
	
	void			HandleError(SQLRETURN ret);
	static void		LogDiag(SQLSMALLINT handleType, SQLHANDLE handle, bool isError);

private:
	SQLHDBC		_connection{ SQL_NULL_HANDLE };
	SQLHSTMT		_statement{ SQL_NULL_HANDLE };
	bool			_connected = false;
};

