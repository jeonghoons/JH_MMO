// UI10 목업 공통 검사: 글꼴이 실제로 읽혔는지 문서 제목에 남깁니다(render.py가 읽음).
// 각 html의 맨 끝에서 <script src="../shared/check.js"></script>로 읽습니다.
// document.fonts.check는 읽기에 실패한 글꼴도 true로 볼 수 있어, 글꼴 면의 status가 loaded인지로 봅니다.
(function () {
  const want = [["JMBody", "400"], ["JMBody", "700"], ["JMTitle", "600"]];
  Promise.all(want.map(([fam, w]) => document.fonts.load(`${w} 16px "${fam}"`, "가나다").catch(() => []))).then(() => {
    const loaded = [...document.fonts].filter(f => f.status === "loaded").map(f => f.family.replace(/"/g, "") + " " + f.weight);
    const missing = want.map(([fam, w]) => fam + " " + w).filter(k => !loaded.includes(k));
    document.title = missing.length ? "fonts:missing " + missing.join(", ") : "fonts:ok " + loaded.join(", ");
  });
})();
