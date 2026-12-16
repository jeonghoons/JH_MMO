-- 회귀 login 묶음(SV1, D-372): 가입 시험 계정 SignupProbe와 그 캐릭터를 지운다 — 매 실행마다 가입 성공 경로를 시험하기 위해(사용자 승인 2026-12-17).
-- SignupProbe 말고는 건드리지 않는다. 경매 기록이 있으면(가입 시험은 경매를 쓰지 않음) 지우지 않고 실패한다.
SET NOCOUNT ON;
SET XACT_ABORT ON;
DECLARE @acc bigint = (SELECT AccountId FROM User_Account WHERE LoginId = N'SignupProbe');
IF @acc IS NULL BEGIN SELECT 'RESET none'; RETURN; END;
DECLARE @pid TABLE (PlayerId bigint);
INSERT @pid SELECT PlayerId FROM Player_Info WHERE AccountId = @acc;
IF EXISTS (SELECT 1 FROM Auction_Listing WHERE SellerId IN (SELECT PlayerId FROM @pid))
   OR EXISTS (SELECT 1 FROM Auction_Sale WHERE BuyerId IN (SELECT PlayerId FROM @pid))
BEGIN SELECT 'RESET refused: auction rows'; RETURN; END;
BEGIN TRAN;
DELETE FROM Player_Item WHERE OwnerId IN (SELECT PlayerId FROM @pid);
DELETE FROM Player_QuickSlot WHERE PlayerId IN (SELECT PlayerId FROM @pid);
DELETE FROM Player_Mail WHERE PlayerId IN (SELECT PlayerId FROM @pid);
DELETE FROM Player_Quest WHERE PlayerId IN (SELECT PlayerId FROM @pid);
DELETE FROM Player_Info WHERE AccountId = @acc;
DELETE FROM User_Info WHERE AccountId = @acc;
DELETE FROM User_Account WHERE AccountId = @acc;
COMMIT;
SELECT 'RESET done';
