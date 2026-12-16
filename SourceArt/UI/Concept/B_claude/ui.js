// B안 화면 조립: shared/data.js의 UI_DATA로 HUD·인벤토리·경매를 그립니다.
// 배치 변경(기능은 같음): HUD는 HP·MP가 액티브 칸 양옆, 경험치는 화면 맨 아래 한 줄 / 인벤토리는 장착 칸이 캐릭터 양옆·가방 8열 /
// 경매는 분류 필터를 왼쪽 세로 목록으로, 탭은 밑줄 탭, 고른 줄의 이름·총액을 구매 줄에 다시 보여 줌.
const D = window.UI_DATA;
const G = D.grades;
const fmt = n => n.toLocaleString("ko-KR");
const h = (html) => { const t = document.createElement("template"); t.innerHTML = html.trim(); return t.content.firstChild; };
const add = (html) => document.body.appendChild(h(html));
const slotNames = { Head: "머리", Top: "상의", Bottom: "하의", Gloves: "장갑", Boots: "신발", Weapon: "무기", Offhand: "보조", None: "기타" };
const gradeNames = { Common: "일반", Uncommon: "고급", Rare: "희귀", Epic: "영웅" };

function slot(it, label, extra = "") {
  if (!it) return `<div class="slot ${extra}">${label ? `<span class="lbl">${label}</span>` : ""}</div>`;
  const graded = it.grade !== "Common";
  return `<div class="slot ${graded ? "graded" : ""} ${extra}" style="--gc:${G[it.grade]}"><img src="${it.icon}">${it.count > 1 ? `<span class="cnt">${it.count}</span>` : ""}</div>`;
}

function hud() {
  const p = D.player;
  add(`<div class="shade"></div>`);
  add(`<div class="cross"></div>`);
  add(`<div class="who shadow">Lv. ${p.level}<b>${p.name}</b></div>`);
  add(`<div class="hud">
    <div class="vital hp shadow"><div class="top"><b class="num">${fmt(p.hp)} <span>/ ${fmt(p.hpMax)}</span></b><span>HP</span></div><div class="bar"><i style="width:${p.hp / p.hpMax * 100}%"></i></div></div>
    <div class="skills">${D.skills.map(s => `<div class="skill">${s.icon ? `<img src="${s.icon}">` : ""}
      ${s.cd ? `<div class="cd" style="height:${s.cdPct}%"></div><div class="cdt">${s.cd}</div>` : ""}
      <span class="key">${s.key}</span>${s.count ? `<span class="cnt">${s.count}</span>` : ""}</div>`).join("")}</div>
    <div class="vital mp shadow"><div class="top"><b class="num">${p.mp} <span>/ ${p.mpMax}</span></b><span>MP</span></div><div class="bar"><i style="width:${p.mp / p.mpMax * 100}%"></i></div></div>
  </div>`);
  add(`<div class="exp"><i style="width:${p.expPct}%"></i><span class="shadow num">EXP ${p.expPct}%</span></div>`);
  add(`<div class="menu">${D.menu.map(([n, k]) => `<div>${n}<kbd>${k}</kbd></div>`).join("")}</div>`);
  add(`<div class="mail shadow">${D.mail}</div>`);
  add(`<div class="tracker shadow"><div class="label">퀘스트</div>${D.questTracker.map(([n, s]) =>
      `<p><span>${n}</span><em class="${/\d/.test(s) ? "" : "done"}">${/\d/.test(s) ? s : s}</em></p>`).join("")}</div>`);
  add(`<div class="interact shadow"><kbd>F</kbd>${D.interact.replace("[F] ", "")}</div>`);
  add(`<div class="notice shadow">${D.notice}</div>`);
}

function inventory() {
  const eq = D.equip.map((it, i) => slot(it, D.equipLabels[i]));
  const bag = D.bag.map((it, i) => slot(it, "", i === D.tooltipIndex ? "hover" : "")).join("");
  add(`<div class="win inv">
    <div class="title"><h1>인벤토리</h1><div class="right"><div class="x">✕</div></div></div>
    <div class="body">
      <div class="paper"><div class="col">${eq.slice(0, 4).join("")}</div>
        <div class="figure"><img src="../shared/character.png"></div>
        <div class="col">${eq.slice(4).join("")}</div></div>
      <div class="bagbar"><span class="label">가방</span><span class="num" style="font-size:13px;color:var(--muted)">${D.bagUsed} / ${D.bagMax}</span></div>
      <div class="bag">${bag}</div>
      <div class="foot"><span class="sel">아이템을 고르세요</span><span class="gold num"><small>골드</small>${fmt(D.player.gold)}</span><div class="btn sm off">버리기</div></div>
    </div></div>`);
  tooltip(D.bag[D.tooltipIndex]);
}

function tooltip(it) {
  const s = document.querySelectorAll(".inv .bag .slot")[D.tooltipIndex].getBoundingClientRect();
  const t = add(`<div class="tip">
    <div class="head"><h3 style="color:${G[it.grade]}">${it.name}</h3><div class="sub">${slotNames[it.slot]} · ${gradeNames[it.grade]}</div></div>
    <div class="rows">${it.atk ? `<div><span>공격력</span><b>+${it.atk}</b></div>` : ""}${it.hp ? `<div><span>최대 HP</span><b>+${it.hp}</b></div>` : ""}
      <div><span>요구 레벨</span><b>${it.lv || 1}</b></div></div>
    <div class="foot"><span>판매가</span><span class="num">${fmt(it.sell)} G</span></div></div>`);
  t.style.left = (s.right + 10) + "px"; t.style.top = (s.top - 4) + "px";
}

function auction() {
  const sel = D.auctionRows[D.auctionSelected];
  const rows = D.auctionRows.map((r, i) => `<tr class="${i === D.auctionSelected ? "sel" : ""}">
    <td><div class="it">${slot(r)}<span>${r.name}<small>×${r.count}</small></span></div></td>
    <td class="num">${fmt(r.unit)}</td><td class="num">${fmt(r.total)}</td><td class="num" style="color:var(--muted)">${r.remain}</td></tr>`).join("");
  add(`<div class="win auc">
    <div class="title"><h1>경매장</h1><div class="right"><span class="gold num"><small>보유</small>${fmt(D.player.gold)} G</span><div class="x">✕</div></div></div>
    <div class="body">
      <div class="tabs">${D.auctionTabs.map((t, i) => `<div class="tab ${i ? "" : "on"}">${t}</div>`).join("")}</div>
      <div class="grid">
        <div class="filters">${D.auctionFilters.map((t, i) => `<div class="${i ? "" : "on"}">${t}</div>`).join("")}</div>
        <div>
          <div class="search"><div class="input ph">아이템 이름</div><div class="btn">검색</div></div>
          <table><tr><th>아이템</th>${D.auctionSorts.map((s, i) => `<th class="${i ? "" : "sorted"}">${s}${i ? "" : " ▲"}</th>`).join("")}</tr>${rows}</table>
          <div class="pager"><div class="btn sm">이전</div><span class="num">${D.auctionPage}</span><div class="btn sm">다음</div><span class="sp"></span><div class="btn sm">새로 고침</div></div>
          <div class="buybar"><div class="info"><b>${sel.name} ×${sel.count}</b><span>${D.auctionInfo}</span></div>
            <span class="label">수량</span><div class="input num">1</div><div class="btn sm">최대</div>
            <div class="btn primary">구매 · ${fmt(sel.unit)} G</div></div>
          <div class="status">검색 결과 21건</div>
        </div></div>
    </div></div>`);
}
