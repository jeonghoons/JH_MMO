-- 2026-12-17 SV1 로그인 보안 (D-372) — 1단계: 비밀번호 해시 열 추가
--   User_Account에 PasswordSalt(16바이트 → 소문자 16진 32자), PasswordHash(32바이트 → 64자), PasswordIter(PBKDF2 반복 횟수)를 NULL 허용으로 더한다.
--   기존 행은 다음 단계에서 채운다: migrate.ps1이 0012를 적용하기 직전에 0012_*.py(평문 → PBKDF2-HMAC-SHA256)를 실행하고,
--   0012가 빈 행이 없는지 확인한 뒤 NOT NULL로 바꾸고 평문 열 LoginPassword를 지운다.
-- 다시 실행해도 안전하다(이미 있는 열은 건너뜀). USE 문이 없다 — migrate.ps1이 대상 DB를 정해 실행한다.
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

IF COL_LENGTH(N'dbo.User_Account', N'PasswordSalt') IS NULL
    ALTER TABLE [dbo].[User_Account] ADD [PasswordSalt] [char](32) NULL, [PasswordHash] [char](64) NULL, [PasswordIter] [int] NULL;

INSERT INTO [dbo].[Schema_Version] ([Version], [Name])
SELECT 11, N'0011_2026-12-17_sv1_password_hash'
WHERE NOT EXISTS (SELECT 1 FROM [dbo].[Schema_Version] WHERE [Version] = 11);

COMMIT TRAN;
