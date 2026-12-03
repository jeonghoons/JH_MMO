#pragma once
#include "Db/DbConnection.h"

class DbConnectionPool
{
public:
	DbConnectionPool();
	~DbConnectionPool();

	bool Connect(int connectionCount, const WCHAR* connectionPath);
	
	DbConnection* Pop();
	void			Push(DbConnection* connection);

private:
	void			Clear();

private:
	SQLHENV		_enviroment = SQL_NULL_HANDLE;
	queue<DbConnection*>	_connectionQueue;
	mutex				_mutex;
};