-- 2026-12-30 추방 기록과 계정 정지
--   User_Account.BannedUntil(이 시각 전에는 로그인을 거부, NULL = 정지 아님)·BanReason(사람이 적는 사유) 추가.
--   Player_Kick_Log(서버가 추방한 기록) 추가. 정지는 서버가 하지 않고 Tools/Account/ban_account.ps1로만 한다.
-- 다시 실행해도 안전하다(이미 있는 열·표는 건너뜀). USE 문이 없다 — migrate.ps1이 대상 DB를 정해 실행한다.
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

IF COL_LENGTH(N'dbo.User_Account', N'BannedUntil') IS NULL
    ALTER TABLE [dbo].[User_Account] ADD [BannedUntil] [datetime2](0) NULL, [BanReason] [nvarchar](200) NULL;

IF OBJECT_ID(N'dbo.Player_Kick_Log', N'U') IS NULL
BEGIN
    CREATE TABLE [dbo].[Player_Kick_Log](
        [KickId] [bigint] IDENTITY(1,1) NOT NULL,
        [AccountId] [bigint] NOT NULL,
        [PlayerId] [bigint] NOT NULL,
        [Reason] [int] NOT NULL,
        [Detail] [nvarchar](200) NOT NULL,
        [CreatedAt] [datetime2](0) NOT NULL CONSTRAINT [DF_Player_Kick_Log_CreatedAt] DEFAULT (sysdatetime()),
     CONSTRAINT [PK_Player_Kick_Log] PRIMARY KEY CLUSTERED ([KickId] ASC)
    ) ON [PRIMARY];
    CREATE NONCLUSTERED INDEX [IX_Player_Kick_Log_Account] ON [dbo].[Player_Kick_Log] ([AccountId] ASC, [KickId] ASC);
END

INSERT INTO [dbo].[Schema_Version] ([Version], [Name])
SELECT 13, N'0013_2026-12-30_kick_ban'
WHERE NOT EXISTS (SELECT 1 FROM [dbo].[Schema_Version] WHERE [Version] = 13);

COMMIT TRAN;
