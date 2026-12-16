// Home Safety - listens to the box over MQTT and shows one overall state + four tiles.
const BROKER = "wss://broker.hivemq.com:8884/mqtt";
const BASE = "casa0016/hoas0411/home-safety";
const TOO_OLD_S = 45;          // the box sends every 10 s, so 45 s of silence means trouble

const $ = (id) => document.getElementById(id);

let data = null;               // last message from the box
let gotAt = 0;                 // when it arrived
let live = false;              // false = the broker's stored copy, could be old
let status = "unknown";        // online / standby / offline
let connected = false;

const client = mqtt.connect(BROKER, {
  clientId: "hs-web-" + Math.random().toString(16).slice(2, 10),
  reconnectPeriod: 5000,
});
client.on("connect", () => { connected = true; client.subscribe(BASE + "/#"); render(); });
client.on("close", () => { connected = false; render(); });
client.on("offline", () => { connected = false; render(); });

client.on("message", (topic, payload, packet) => {
  if (topic.endsWith("/status")) {
    const before = status;
    status = payload.toString();
    if (before === "online" && status === "offline") notifyUser("No signal", "The home safety box has gone offline.");
  } else if (topic.endsWith("/data")) {
    let d;
    try { d = JSON.parse(payload.toString()); } catch { return; }
    if (!packet.retain) checkNewAlarms(data, d);   // only real, live changes - not the stored copy
    data = d;
    gotAt = Date.now();
    live = !packet.retain;
  }
  render();
});

function ago(s) {
  if (s < 10) return "just now";
  if (s < 60) return Math.round(s) + " s ago";
  if (s < 3600) return Math.round(s / 60) + " min ago";
  if (s < 86400) return Math.round(s / 3600) + " h ago";
  return Math.round(s / 86400) + " days ago";
}

// set a tile's colour class and the little label in its corner
function tile(id, cls, chip) {
  $(id).className = "tile " + (cls || "");
  $(id + "-c").textContent = chip || "";
}

// words ("Clear", "Now") get slightly smaller type than numbers
function word(id, text) {
  $(id).textContent = text;
  $(id).classList.add("word");
}

function render() {
  const age = gotAt ? (Date.now() - gotAt) / 1000 : Infinity;
  const old = !connected || status === "offline" || (live && age > TOO_OLD_S);
  const standby = status === "standby" || (data && data.power === "standby");

  // ---- overall state ----
  let state = "none", title = "Connecting", detail = "";
  if (!data) {
    title = connected ? "Waiting" : "Connecting";
    detail = connected ? "No data from the box yet" : "";
  } else if (old) {
    title = "No signal";
    // only give a time if we actually saw the box send it; a stored copy has no real age
    detail = live ? "Box last heard from " + ago(age) : "The box is offline";
  } else if (standby) {
    title = "Standby";
    detail = "Monitoring is switched off";
  } else {
    const a = data.alarm || {};
    const issues = [];
    if (a.cold) issues.push("Room is cold");
    if (a.air) issues.push("Poor air");
    if (a.gas) {
      state = "danger"; title = "Emergency"; detail = "Gas detected — open windows and leave";
    } else if (a.inactive) {
      state = "danger"; title = "Emergency"; detail = "No movement for a long time — please check on them";
    } else if (issues.length) {
      state = "warn"; title = "Warning"; detail = issues.join(" · ");
    } else {
      state = "safe"; title = "Safe"; detail = "Everything looks normal";
    }
  }
  document.body.dataset.state = state;
  document.body.classList.toggle("old", !!data && (old || standby));
  $("state").textContent = title;
  $("detail").textContent = detail || " ";
  let foot = "\u00a0";
  if (data && live) foot = "Updated " + ago(age);
  else if (data && old) foot = "Showing the last reading it sent";
  else if (data) foot = "Waiting for live data";
  $("updated").textContent = foot;

  if (!data) return;
  const d = data, a = d.alarm || {};

  // ---- gas ----
  if (d.mics === "ok" && d.co !== null) {
    word("gas-v", a.gas ? "Detected" : "Clear");
    $("gas-s").textContent = "level " + Number(d.co).toFixed(2);
    tile("gas", a.gas ? "bad" : "ok", a.gas ? "Alarm" : "OK");
  } else {
    word("gas-v", d.mics === "none" ? "—" : "Warming");
    $("gas-s").textContent = d.mics === "none" ? "sensor missing" : "sensor heating up";
    tile("gas", "", "");
  }

  // ---- temperature ----
  $("temp-v").textContent = d.t === null ? "–" : Number(d.t).toFixed(1);
  $("temp-s").textContent = d.rh === null ? "\u00a0" : "humidity " + Math.round(d.rh) + "%";
  tile("temp", a.cold ? "warn" : "ok", a.cold ? "Cold" : "OK");

  // ---- air ----
  $("air-v").textContent = d.tvoc ?? "–";
  $("air-s").textContent = "CO\u2082 " + (d.eco2 ?? "–") + " ppm";
  tile("air", a.air ? "warn" : "ok", a.air ? "Poor" : "OK");

  // ---- activity ----
  if (a.inactive) {
    const s = d.last_motion_s >= 0 ? d.last_motion_s + (live ? age : 0) : -1;
    word("act-v", s >= 0 ? ago(s).replace(" ago", "") : "None");
    $("act-s").textContent = "no movement — check on them";
    tile("act", "bad", "Alert");
  } else if (d.motion) {
    word("act-v", "Now");
    $("act-s").textContent = "someone is moving";
    tile("act", "active", "Moving");
  } else if (d.last_motion_s >= 0) {
    const s = d.last_motion_s + (live ? age : 0);
    word("act-v", s < 60 ? "<1 min" : ago(s).replace(" ago", ""));
    $("act-s").textContent = "since last movement";
    tile("act", "", "Quiet");
  } else {
    word("act-v", "—");
    $("act-s").textContent = "no movement yet";
    tile("act", "", "");
  }
}
setInterval(render, 1000);
render();

if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});

// ---------- alerts ----------
// Pops up a phone / desktop notification when a new alarm starts.
// Only works while the page (or the installed app) is open - there's no server to push from.
// iPhone: only works after "Add to Home Screen" and opening it from there (iOS 16.4+).

function checkNewAlarms(prev, d) {
  if (!prev || !d.alarm) return;
  const p = prev.alarm || {};
  if (d.alarm.gas && !p.gas) notifyUser("Emergency: gas detected", "Open windows and leave the home.", true);
  if (d.alarm.cold && !p.cold) notifyUser("Warning: room is cold", "Temperature is " + Number(d.t).toFixed(1) + " °C.");
  if (d.alarm.inactive && !p.inactive) notifyUser("Emergency: no movement", "No movement for a long time. Please check on them.", true);
  if (d.alarm.air && !p.air) notifyUser("Warning: poor air", "TVOC " + d.tvoc + " ppb. Open a window.");
}

async function notifyUser(title, body, urgent) {
  if (!("Notification" in window) || Notification.permission !== "granted") return;
  const opts = {
    body,
    icon: "icons/icon-192.png",
    badge: "icons/icon-192.png",
    tag: title,                       // same alarm again replaces the old one instead of stacking up
    renotify: true,
    requireInteraction: !!urgent,     // gas alarm stays on screen until tapped
    vibrate: urgent ? [400, 200, 400, 200, 400] : [200, 100, 200],
  };
  try {
    const reg = await navigator.serviceWorker.ready;
    reg.showNotification(title, opts);
  } catch {
    try { new Notification(title, opts); } catch {}
  }
}

const btn = $("alerts");
const isIOS = /iphone|ipad|ipod/i.test(navigator.userAgent);
const installed = window.matchMedia("(display-mode: standalone)").matches || navigator.standalone;

function updateAlertsButton() {
  if (!("Notification" in window)) {
    // iPhone in Safari: notifications only exist once it's added to the Home Screen
    if (isIOS && !installed) {
      btn.hidden = false;
      btn.disabled = true;
      $("alerts-t").textContent = "For alerts: Share → Add to Home Screen";
    }
    return;
  }
  btn.hidden = false;
  if (Notification.permission === "granted") {
    $("alerts-t").textContent = "Alerts on";
    btn.disabled = true;
  } else if (Notification.permission === "denied") {
    $("alerts-t").textContent = "Alerts blocked in browser settings";
    btn.disabled = true;
  }
}
btn.addEventListener("click", async () => {
  const result = await Notification.requestPermission();
  if (result === "granted") notifyUser("Alerts are on", "You'll get a notification when an alarm starts.");
  updateAlertsButton();
});
updateAlertsButton();
