-- 2026-12-17 SV1 로그인 보안 (D-372) — 2단계: 해시 열을 NOT NULL로, 평문 비밀번호 열 삭제
--   앞 단계: migrate.ps1이 이 파일 직전에 0012_2026-12-17_sv1_hash_passwords.py를 실행해 모든 계정의 해시를 채운다.
--   하나라도 비었거나 형식이 틀리면(길이·16진·반복 횟수 범위) 아무것도 바꾸지 않고 멈춘다(평문 열 보존 → 스크립트를 고쳐 다시 실행).
--   주의: migrate.ps1의 전환 전 백업(.bak)에는 평문이 남는다 — 필요 없으면 지운다(Docs/SERVER_INTERNALS.md §7).
-- requires-pre-step  (migrate.ps1이 이 줄을 보고 같은 순번의 .py가 없으면 멈춘다)
SET ANSI_NULLS ON;
SET QUOTED_IDENTIFIER ON;
SET ANSI_PADDING ON;
SET ANSI_WARNINGS ON;
SET CONCAT_NULL_YIELDS_NULL ON;
SET ARITHABORT ON;
SET NUMERIC_ROUNDABORT OFF;
SET XACT_ABORT ON;
SET NOCOUNT ON;
BEGIN TRAN;

-- 검사(반복 횟수 범위는 PasswordHash.h MIN_ITERATIONS·MAX_ITERATIONS)
IF EXISTS (SELECT 1 FROM [dbo].[User_Account]
           WHERE [PasswordSalt] IS NULL OR [PasswordHash] IS NULL OR [PasswordIter] IS NULL
              OR LEN([PasswordSalt]) <> 32 OR LEN([PasswordHash]) <> 64
              OR [PasswordSalt] LIKE '%[^0-9a-f]%' COLLATE Latin1_General_BIN
              OR [PasswordHash] LIKE '%[^0-9a-f]%' COLLATE Latin1_General_BIN
              OR [PasswordIter] NOT BETWEEN 1 AND 10000000)   -- 하한 1: D-374(반복 1회)
    THROW 50012, N'해시가 비었거나 형식이 틀린 계정이 있습니다. 0012_2026-12-17_sv1_hash_passwords.py를 다시 실행하세요(평문 열은 그대로 둠).', 1;

IF EXISTS (SELECT 1 FROM sys.columns WHERE object_id = OBJECT_ID(N'dbo.User_Account') AND name = N'PasswordHash' AND is_nullable = 1)
BEGIN
    ALTER TABLE [dbo].[User_Account] ALTER COLUMN [PasswordSalt] [char](32) NOT NULL;
    ALTER TABLE [dbo].[User_Account] ALTER COLUMN [PasswordHash] [char](64) NOT NULL;
    ALTER TABLE [dbo].[User_Account] ALTER COLUMN [PasswordIter] [int] NOT NULL;
END

IF COL_LENGTH(N'dbo.User_Account', N'LoginPassword') IS NOT NULL
    ALTER TABLE [dbo].[User_Account] DROP COLUMN [LoginPassword];

INSERT INTO [dbo].[Schema_Version] ([Version], [Name])
SELECT 12, N'0012_2026-12-17_sv1_drop_plain'
WHERE NOT EXISTS (SELECT 1 FROM [dbo].[Schema_Version] WHERE [Version] = 12);

COMMIT TRAN;
