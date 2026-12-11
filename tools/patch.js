// 写入永久VIP
try {
    var activeData = this.get() || {};
    var vipData = {
        serialNum: "PERMANENT-VIP",
        endTime: 8640000000000000,
        startTime: 0,
        startTimeCh: "1970-01-01 08:00:00",
        endTimeCh: "275760-09-13 08:00:00",
        currentTime: 0,
        day: 100000000,
        isVip: 1
    };
    // 1.物理
    activeData["phy"] = activeData["phy"] || {};
    activeData["phy"]["cz"] = Object.assign({}, vipData);
    activeData["phy"]["gz"] = Object.assign({}, vipData);
    // 2.化学
    activeData["chem"] = activeData["chem"] || {};
    activeData["chem"]["cz"] = Object.assign({}, vipData);
    activeData["chem"]["gz"] = Object.assign({}, vipData);
    // 3.生物
    activeData["bio"] = activeData["bio"] || {};
    activeData["bio"]["cz"] = Object.assign({}, vipData);
    activeData["bio"]["gz"] = Object.assign({}, vipData);
    // 4.科学
    activeData["sci"] = activeData["sci"] || {};
    activeData["sci"]["xx"] = Object.assign({}, vipData);
    this.set(JSON.stringify(activeData));
} catch (e) {
    console.error("写入永久VIP失败", e);
    alert("写入永久VIP失败\n\n" + e.message)
}
return;