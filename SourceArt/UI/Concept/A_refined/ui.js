// A안 화면 조립: shared/data.js의 UI_DATA로 HUD·인벤토리·경매를 그립니다. 배치는 지금 게임과 같게 둡니다.
const D = window.UI_DATA;
const G = D.grades;
const fmt = n => n.toLocaleString("ko-KR");
const h = (html) => { const t = document.createElement("template"); t.innerHTML = html.trim(); return t.content.firstChild; };
const add = (html) => document.body.appendChild(h(html));
const slotNames = { Head: "머리", Top: "상의", Bottom: "하의", Gloves: "장갑", Boots: "신발", Weapon: "무기", Offhand: "보조", None: "기타" };

function slot(it, label, extra = "") {
  if (!it) return `<div class="slot empty ${extra}">${label ? `<span class="lbl">${label}</span>` : ""}</div>`;
  return `<div class="slot ${extra}" style="border-color:${G[it.grade]}"><img src="${it.icon}">${it.count > 1 ? `<span class="cnt">${it.count}</span>` : ""}</div>`;
}

function hud() {
  const p = D.player;
  add(`<div class="cross"></div>`);
  add(`<div class="hud-player shadow">
    <div class="who"><b>Lv. ${p.level}</b>${p.name}</div>
    <div class="bar hp"><i style="width:${p.hp / p.hpMax * 100}%"></i><span>${fmt(p.hp)} / ${fmt(p.hpMax)}</span></div>
    <div class="bar mp"><i style="width:${p.mp / p.mpMax * 100}%"></i><span>${p.mp} / ${p.mpMax}</span></div>
    <div class="bar exp"><i style="width:${p.expPct}%"></i></div>
  </div>`);
  add(`<div class="skills">${D.skills.map(s => `<div class="skill">${s.icon ? `<img src="${s.icon}">` : ""}
      ${s.cd ? `<div class="cd" style="height:${s.cdPct}%"></div><div class="cdt">${s.cd}</div>` : ""}
      <span class="key">${s.key}</span>${s.count ? `<span class="cnt">${s.count}</span>` : ""}</div>`).join("")}</div>`);
  // 경험치 수치: 바 옆 작은 글자
  document.querySelector(".bar.exp").insertAdjacentHTML("afterend", `<div style="text-align:right;font-size:12px;color:var(--hl);margin-top:1px">EXP ${p.expPct}%</div>`);
  add(`<div class="menu">${D.menu.map(([n, k]) => `<div class="btn">${n}<small>${k}</small></div>`).join("")}</div>`);
  add(`<div class="mail">${D.mail}</div>`);
  add(`<div class="tracker shadow"><h2>퀘스트</h2>${D.questTracker.map(([n, s]) => `<p>${n} <em>${/\d/.test(s) ? s : "· " + s}</em></p>`).join("")}</div>`);
  add(`<div class="interact"><b>[F]</b> ${D.interact.replace("[F] ", "")}</div>`);
  add(`<div class="notice shadow">${D.notice}</div>`);
}

function inventory() {
  const eq = D.equip.map((it, i) => slot(it, D.equipLabels[i])).join("");
  const bag = D.bag.map((it, i) => slot(it, "", i === D.tooltipIndex ? "hover" : "")).join("");
  add(`<div class="win inv">
    <div class="title"><h1>인벤토리</h1><div class="right"><div class="x">✕</div></div></div>
    <div class="body">
      <div class="cols"><div class="equip">${eq}</div>
        <div class="portrait"><img src="../shared/character.png"></div>
        <div class="bag">${bag}</div></div>
      <div class="foot"><span>${D.bagUsed} / ${D.bagMax}</span><span class="sel">아이템을 고르세요</span>
        <span class="gold"><small>골드</small>${fmt(D.player.gold)}</span><div class="btn sm off">버리기</div></div>
    </div></div>`);
  tooltip(D.bag[D.tooltipIndex]);
}

function tooltip(it) {
  const s = document.querySelectorAll(".inv .bag .slot")[D.tooltipIndex].getBoundingClientRect();
  const t = add(`<div class="tip"><h3 style="color:${G[it.grade]}">${it.name}</h3><div class="sub">${slotNames[it.slot]} · ${it.grade}</div><hr>
    ${it.atk ? `<div>공격력 +${it.atk}</div>` : ""}${it.hp ? `<div>최대 HP +${it.hp}</div>` : ""}
    <div class="sub">요구 레벨 ${it.lv || 1}</div><hr><div class="sub">판매가 ${fmt(it.sell)} G</div></div>`);
  t.style.left = (s.left - 250) + "px"; t.style.top = (s.top + 8) + "px";
}

function auction() {
  const rows = D.auctionRows.map((r, i) => `<tr class="${i === D.auctionSelected ? "sel" : ""}">
    <td>${slot(r)}<span>${r.name} ×${r.count}</span></td><td>${fmt(r.unit)} G</td><td>${fmt(r.total)} G</td><td>${r.remain}</td></tr>`).join("");
  add(`<div class="win auc">
    <div class="title"><h1>경매장</h1><div class="right"><span style="color:var(--hl);font-weight:700">${fmt(D.player.gold)} G</span><div class="x">✕</div></div></div>
    <div class="body">
      <div class="tabs">${D.auctionTabs.map((t, i) => `<div class="btn ${i ? "" : "on"}">${t}</div>`).join("")}</div>
      <div class="filters">${D.auctionFilters.map((t, i) => `<div class="btn sm ${i ? "" : "on"}">${t}</div>`).join("")}</div>
      <div class="search"><div class="input ph">아이템 이름</div><div class="btn">검색</div></div>
      <table><tr><th>아이템</th>${D.auctionSorts.map((s, i) => `<th class="${i ? "" : "sorted"}">${s}${i ? "" : " ▲"}</th>`).join("")}</tr>${rows}</table>
      <div class="pager"><div class="btn sm">이전</div><span>${D.auctionPage}</span><div class="btn sm">다음</div><div class="btn sm">새로 고침</div></div>
      <div class="buy"><span class="info">${D.auctionInfo}</span><span>수량</span><div class="input">1</div><div class="btn sm">최대</div><div class="btn">구매</div></div>
      <div class="status">검색 결과 21건</div>
    </div></div>`);
}
