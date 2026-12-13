#include "wifi_service.h"
#include "pc_remote.h"
#include "drv_wlan.h"
#include <rtthread.h>
#include <wlan_mgnt.h>
#include <wlan_prot.h>
#include <lwip/netif.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static volatile WifiState_t wifi_state = WIFI_STATE_INIT;
static char wifi_ip[20] = "0.0.0.0";
static char wifi_ssid[33] = "Pandora-Alarm";
static char req_sta_ssid[33] = "";
static char req_sta_pass[65] = "";
static volatile uint8_t pending_action = 0; /* 0=none, 1=AP, 2=STA */

static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1,viewport-fit=cover'>"
"<title>Pandora 智能闹钟</title><style>"
":root{--bg:#f5f5f7;--card:#ffffff;--txt:#1d1d1f;--sub:#6e6e73;--mut:#86868b;--blue:#0071e3;--blueh:#0077ed;--red:#ff3b30;--grn:#34c759;--org:#ff9500;--seg:#e8e8ed;--line:rgba(0,0,0,.07)}"
"*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}"
"body{margin:0;background:var(--bg);color:var(--txt);font-family:-apple-system,BlinkMacSystemFont,'SF Pro Display','SF Pro Text','PingFang SC','Helvetica Neue',sans-serif;-webkit-font-smoothing:antialiased;padding-bottom:44px}"
".nav{position:sticky;top:0;z-index:10;background:rgba(255,255,255,.78);backdrop-filter:saturate(180%) blur(20px);-webkit-backdrop-filter:saturate(180%) blur(20px);border-bottom:1px solid var(--line)}"
".navi{max-width:680px;margin:0 auto;padding:12px 20px;display:flex;align-items:center;justify-content:space-between}"
".brand{font-size:17px;font-weight:600;letter-spacing:-.02em;display:flex;align-items:center;gap:8px}"
".dot{width:8px;height:8px;border-radius:50%;background:var(--grn);box-shadow:0 0 0 3px rgba(52,199,89,.18)}"
".dot.ring{background:var(--red);box-shadow:0 0 0 4px rgba(255,59,48,.22);animation:p 1s infinite}"
"@keyframes p{50%{transform:scale(1.25);opacity:.7}}"
".badge{font-size:12px;font-weight:500;color:var(--sub);background:rgba(0,0,0,.045);padding:5px 11px;border-radius:980px}"
".wrap{max-width:680px;margin:0 auto;padding:22px 16px;display:grid;gap:16px}"
".card{background:var(--card);border:1px solid rgba(0,0,0,.04);border-radius:22px;padding:22px 24px;box-shadow:0 4px 24px rgba(0,0,0,.04)}"
".hero{text-align:center;padding:28px 24px}"
".eyebrow{font-size:12px;font-weight:600;letter-spacing:.04em;color:var(--sub);text-transform:uppercase;margin-bottom:6px}"
".clk{font-size:54px;font-weight:700;letter-spacing:-.035em;line-height:1.05;font-variant-numeric:tabular-nums;margin:4px 0 8px}"
".meta{font-size:14px;color:var(--sub);margin-bottom:18px}"
".ringbox{display:none;background:rgba(255,59,48,.07);border:1px solid rgba(255,59,48,.2);border-radius:16px;padding:14px 16px;margin:0 auto 18px;max-width:420px}"
".ringbox.on{display:block}"
".ringdir{font-size:22px;font-weight:700;color:var(--red);margin-bottom:4px}"
".ringsub{font-size:13px;color:#b42318}"
".acts{display:flex;justify-content:center;gap:10px;flex-wrap:wrap}"
".btn{border:none;border-radius:980px;padding:10px 20px;font-size:14px;font-weight:500;cursor:pointer;transition:all .18s ease;font-family:inherit}"
".btn:active{transform:scale(.97)}"
".btn-pri{background:var(--blue);color:#fff}.btn-pri:hover{background:var(--blueh)}"
".btn-soft{background:#f2f2f7;color:var(--txt)}.btn-soft:hover{background:#e5e5ea}"
".btn-warn{background:rgba(255,149,0,.13);color:#c96a00}.btn-warn:hover{background:rgba(255,149,0,.2)}"
".btn-red{background:rgba(255,59,48,.12);color:var(--red)}.btn-red:hover{background:rgba(255,59,48,.2)}"
".hd{display:flex;align-items:center;justify-content:space-between;margin-bottom:16px}"
".hd h2{margin:0;font-size:18px;font-weight:600;letter-spacing:-.015em}"
".row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:11px 0;border-top:1px solid var(--line)}"
".row:first-of-type{border-top:none;padding-top:2px}"
".row:last-of-type{padding-bottom:2px}"
".lbl{font-size:14px;font-weight:500}.lbl small{display:block;font-size:12px;color:var(--mut);font-weight:400;margin-top:2px}"
".seg{display:inline-flex;background:var(--seg);padding:3px;border-radius:11px;gap:2px}"
".seg button{border:none;background:transparent;color:var(--sub);padding:6px 12px;border-radius:8px;font-size:13px;font-weight:500;cursor:pointer;transition:all .16s;font-family:inherit}"
".seg button.on{background:#fff;color:var(--txt);box-shadow:0 1px 4px rgba(0,0,0,.12)}"
".sw{position:relative;width:48px;height:28px;flex:0 0 auto}"
".sw input{opacity:0;width:0;height:0}"
".sl{position:absolute;inset:0;background:#d1d1d6;border-radius:980px;cursor:pointer;transition:.2s}"
".sl:before{content:'';position:absolute;width:24px;height:24px;left:2px;top:2px;background:#fff;border-radius:50%;box-shadow:0 2px 5px rgba(0,0,0,.2);transition:.2s}"
".sw input:checked+.sl{background:var(--grn)}"
".sw input:checked+.sl:before{transform:translateX(20px)}"
"input[type=time],input[type=date],input[type=number],input[type=text],input[type=password]{background:#f2f2f7;border:1px solid transparent;border-radius:11px;padding:8px 10px;font-size:14px;color:var(--txt);font-family:inherit;outline:none;transition:.16s}"
"input:focus{background:#fff;border-color:var(--blue);box-shadow:0 0 0 3px rgba(0,113,227,.16)}"
".chips{display:flex;gap:6px;flex-wrap:wrap;margin-top:8px}"
".chip{border:none;border-radius:980px;padding:6px 12px;font-size:13px;font-weight:500;background:#f2f2f7;color:var(--sub);cursor:pointer;transition:.15s}"
".chip.on{background:var(--blue);color:#fff;box-shadow:0 2px 8px rgba(0,113,227,.25)}"
".subbox{margin-top:10px;padding:12px 14px;background:#f5f5f7;border-radius:14px;display:none}"
".subbox.on{display:block}"
".tgrid{display:grid;grid-template-columns:1fr 1fr;gap:12px}"
".tbox{background:#f5f5f7;border-radius:16px;padding:14px;display:flex;flex-direction:column;gap:10px}"
".tbig{font-size:30px;font-weight:700;letter-spacing:-.02em;font-variant-numeric:tabular-nums}"
"@media(max-width:560px){.tgrid{grid-template-columns:1fr}}"
".imu{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:6px}"
".tile{background:#f5f5f7;border-radius:14px;padding:12px 14px}"
".tile span{font-size:12px;color:var(--sub);display:block}.tile b{font-size:20px;font-weight:600;font-variant-numeric:tabular-nums}"
".wrow{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}.wrow input{flex:1;min-width:120px}"
".ft{text-align:center;font-size:12px;color:var(--mut);margin-top:4px}"
"@media(max-width:480px){.clk{font-size:44px}.card{padding:18px}.row{flex-direction:column;align-items:flex-start}}"
"</style></head><body>"
"<nav class='nav'><div class='navi'>"
"<div class='brand'><span id='dot' class='dot'></span><span>Pandora 闹钟</span></div>"
"<div id='pill' class='badge'>连接中...</div></div></nav>"
"<main class='wrap'>"
"<section class='card hero'>"
"<div class='eyebrow' id='dt'>---- -- --</div>"
"<div class='clk' id='tm'>--:--:--</div>"
"<div class='meta' id='meta'>正在同步设备状态</div>"
"<div id='rbox' class='ringbox'><div class='ringdir' id='rdir'>--</div><div class='ringsub' id='rsub'>请按屏幕中文指引倾斜，倾错一次总次数加一</div></div>"
"<div class='acts'>"
"<button class='btn btn-pri' onclick='syncT()'>同步本机时间</button>"
"<button class='btn btn-warn' onclick=\"cmd('TEST')\">测试响铃</button>"
"<button class='btn btn-red' onclick=\"cmd('STOP')\">停止响铃</button>"
"</div></section>"
"<section class='card'>"
"<div class='hd'><h2>多闹钟与挑战</h2><label class='sw' title='当前闹钟开关'><input id='ae' type='checkbox' onchange='setAlm()'><span class='sl'></span></label></div>"
"<div class='chips' id='aslots' style='margin:0 0 12px'>"
"<button class='chip' onclick=\"cmd('SELALM 0')\">闹钟1</button>"
"<button class='chip' onclick=\"cmd('SELALM 1')\">闹钟2</button>"
"<button class='chip' onclick=\"cmd('SELALM 2')\">闹钟3</button>"
"<button class='chip' onclick=\"cmd('SELALM 3')\">闹钟4</button>"
"</div>"
"<div class='row'><div class='lbl'>闹钟时间<small>可分别设置 4 组独立闹钟</small></div>"
"<div style='display:flex;gap:8px;align-items:center'><input id='at' type='time' value='08:30'><button class='btn btn-pri' style='padding:8px 16px' onclick='setAlm()'>保存</button></div></div>"
"<div class='row'><div class='lbl'>手动调整时间<small>在手机上自定义开发板日期与时间</small></div>"
"<div style='display:flex;gap:6px;flex-wrap:wrap;align-items:center'><input id='md' type='date'><input id='mt' type='time' step='1'><button class='btn btn-pri' style='padding:8px 14px' onclick='setManTime()'>应用</button></div></div>"
"<div class='row' style='flex-direction:column;align-items:stretch'>"
"<div style='display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap'>"
"<div class='lbl'>闹钟重复规则<small id='rinfo'>每天响铃</small></div>"
"<div class='seg' id='s-rmode'><button onclick='setRmode(0)'>每天</button><button onclick='setRmode(1)'>星期</button><button onclick='setRmode(2)'>每隔X天</button></div></div>"
"<div id='box-wd' class='subbox'><div class='chips' id='wchips'>"
"<button class='chip' onclick='togWd(0)'>周一</button><button class='chip' onclick='togWd(1)'>周二</button>"
"<button class='chip' onclick='togWd(2)'>周三</button><button class='chip' onclick='togWd(3)'>周四</button>"
"<button class='chip' onclick='togWd(4)'>周五</button><button class='chip' onclick='togWd(5)'>周六</button>"
"<button class='chip' onclick='togWd(6)'>周日</button>"
"<button class='btn btn-soft' style='padding:5px 10px;font-size:12px' onclick='setWdMask(31)'>工作日</button>"
"<button class='btn btn-soft' style='padding:5px 10px;font-size:12px' onclick='setWdMask(96)'>周末</button>"
"</div></div>"
"<div id='box-iv' class='subbox'><div style='display:flex;gap:8px;flex-wrap:wrap;align-items:center;font-size:13px'>"
"<span>每隔</span><input id='idays' type='number' min='1' max='30' value='2' style='width:68px'><span>天就响一次</span>"
"<button class='btn btn-pri' style='padding:7px 14px' onclick='setIv()'>应用周期</button>"
"</div></div></div>"
"<div class='row'><div class='lbl'>倾斜验证次数<small>若倾斜方向错误，需完成次数会自动 +1</small></div>"
"<div class='seg' id='s-steps'><button onclick=\"cmd('STEPS 1')\">1次</button><button onclick=\"cmd('STEPS 2')\">2次</button><button onclick=\"cmd('STEPS 3')\">3次</button><button onclick=\"cmd('STEPS 4')\">4次</button></div></div>"
"<div class='row'><div class='lbl'>测试按键关闭 (WK_UP)<small>正式使用时可关闭此项以强制倾斜解锁</small></div>"
"<label class='sw'><input id='bd' type='checkbox' onchange=\"cmd('BTNDISMISS '+(this.checked?1:0))\"><span class='sl'></span></label></div>"
"</section>"
"<section class='card'>"
"<div class='hd'><h2>倒计时与秒表</h2><span id='cdbadge' class='badge'>待机中</span></div>"
"<div class='tgrid'>"
"<div class='tbox'><div style='display:flex;justify-content:space-between;align-items:center'><span style='font-size:13px;font-weight:600'>倒计时</span>"
"<div style='display:flex;gap:4px'><button class='chip' onclick=\"cmd('CD SET 60')\">1分</button><button class='chip' onclick=\"cmd('CD SET 300')\">5分</button><button class='chip' onclick=\"cmd('CD SET 900')\">15分</button></div></div>"
"<div class='tbig' id='cdtm'>05:00</div>"
"<div style='display:flex;gap:6px;align-items:center'><input id='cdm' type='number' min='0' max='999' value='5' style='width:64px'><span>分</span>"
"<input id='cds' type='number' min='0' max='59' value='0' style='width:58px'><span>秒</span>"
"<button class='btn btn-soft' style='padding:6px 11px;font-size:12px' onclick='setCd()'>设定</button></div>"
"<div style='display:flex;gap:6px;flex-wrap:wrap'>"
"<button class='btn btn-pri' style='padding:7px 13px;font-size:13px' id='cdgo' onclick='togCd()'>开始</button>"
"<button class='btn btn-soft' style='padding:7px 13px;font-size:13px' onclick=\"cmd('CD RESET')\">复位</button>"
"<button class='btn btn-red' style='padding:7px 13px;font-size:13px' onclick=\"cmd('CD STOP')\">停铃</button></div></div>"
"<div class='tbox'><div style='display:flex;justify-content:space-between;align-items:center'><span style='font-size:13px;font-weight:600'>秒表计时</span><span id='swst' style='font-size:12px;color:var(--sub)'>待机</span></div>"
"<div class='tbig' id='swtm'>00:00.0</div>"
"<div style='font-size:12px;color:var(--mut)'>支持板端与手机同步启停、清零与实时查看</div>"
"<div style='display:flex;gap:6px;flex-wrap:wrap;margin-top:auto'>"
"<button class='btn btn-pri' style='padding:7px 13px;font-size:13px' id='swgo' onclick='togSw()'>开始</button>"
"<button class='btn btn-soft' style='padding:7px 13px;font-size:13px' onclick=\"cmd('SW RESET')\">清零</button></div></div>"
"</div></section>"
"<section class='card'>"
"<div class='hd'><h2>震动与提示音</h2><button class='btn btn-soft' style='padding:7px 14px;font-size:13px' onclick=\"cmd('CAL')\">姿态归零</button></div>"
"<div class='row'><div class='lbl'>电机 / 舵机震动</div>"
"<div class='seg' id='s-vib'><button onclick=\"cmd('VIB 0')\">关</button><button onclick=\"cmd('VIB 1')\">轻</button><button onclick=\"cmd('VIB 2')\">中</button><button onclick=\"cmd('VIB 3')\">强</button></div></div>"
"<div class='row'><div class='lbl'>蜂鸣器模式</div>"
"<div class='seg' id='s-beep'><button onclick=\"cmd('BEEP 0')\">静</button><button onclick=\"cmd('BEEP 1')\">柔</button><button onclick=\"cmd('BEEP 2')\">标</button><button onclick=\"cmd('BEEP 3')\">急</button></div></div>"
"<div class='row'><div class='lbl'>蜂鸣器类型</div>"
"<div class='seg' id='s-btype'><button onclick=\"cmd('BEEPTYPE 0')\">有源</button><button onclick=\"cmd('BEEPTYPE 1')\">无源音调</button></div></div>"
"<div class='imu'><div class='tile'><span>左右倾角 (Roll)</span><b id='ir'>0.0°</b></div>"
"<div class='tile'><span>前后倾角 (Pitch)</span><b id='ip'>0.0°</b></div></div>"
"</section>"
"<section class='card'>"
"<div class='hd'><h2>Wi-Fi 网络设置</h2><span id='wip' class='badge'>--</span></div>"
"<div style='font-size:13px;color:var(--sub)'>可接入 2.4GHz 路由器，或随时切回开发板自带热点 Pandora-Alarm。</div>"
"<div class='wrow'><input id='ss' type='text' placeholder='2.4GHz Wi-Fi 名称'><input id='pw' type='password' placeholder='Wi-Fi 密码'>"
"<button class='btn btn-pri' onclick='connWifi()'>连接网络</button><button class='btn btn-soft' onclick=\"cmd('WIFIAP')\">切回热点</button></div>"
"</section>"
"<div class='ft'>Pandora STM32L475 · USB 串口 (COM10) 与板载 Wi-Fi 双通道控制</div>"
"</main><script>"
"const dn=['向左倾斜 ←','向右倾斜 →','向前倾斜 ↑','向后倾斜 ↓'],sn=['待机','设置中','响铃中','已关闭','倒计时','秒表中'];"
"let busy=false,tSeed=false,curWmask=31,curCdSt=0,curSwSt=0,curAct=0,lastSlotShown=-1;"
"function greet(hh){let h=parseInt(hh,10);if(isNaN(h))return'';if(h>=5&&h<=10)return'早安!';if(h>=11&&h<=13)return'中午好!';if(h>=14&&h<=17)return'下午好!';if(h>=18&&h<=21)return'晚上好!';return'晚安!';}"
"async function cmd(c){try{let r=await fetch('/api/cmd?c='+encodeURIComponent(c));upd(await r.json());}catch{}}"
"function syncT(){let d=new Date(),p=n=>String(n).padStart(2,'0');tSeed=false;"
"cmd(`TIME ${d.getFullYear()}-${p(d.getMonth()+1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`);}"
"function setManTime(){let d=document.getElementById('md').value,t=document.getElementById('mt').value;if(!d||!t)return;if(t.length===5)t+=':00';tSeed=true;cmd('TIME '+d+' '+t);}"
"function setAlm(){let v=document.getElementById('at').value||'08:30',en=document.getElementById('ae').checked?1:0;cmd('ALM '+curAct+' '+v+' '+en);}"
"function setRmode(m){cmd('RMODE '+curAct+' '+m);}"
"function setWdMask(m){cmd('WEEKDAYS '+curAct+' '+m);}"
"function togWd(i){let nm=curWmask^(1<<i);if(!nm)nm=1<<i;cmd('WEEKDAYS '+curAct+' '+nm);}"
"function setIv(){let d=Math.max(1,Math.min(30,parseInt(document.getElementById('idays').value,10)||2));cmd('INTERVAL '+curAct+' '+d);}"
"function setCd(){let m=Math.max(0,parseInt(document.getElementById('cdm').value,10)||0),s=Math.max(0,Math.min(59,parseInt(document.getElementById('cds').value,10)||0));let tot=m*60+s;if(tot>0)cmd('CD SET '+tot);}"
"function togCd(){cmd(curCdSt===1?'CD PAUSE':'CD START');}"
"function togSw(){cmd(curSwSt===1?'SW PAUSE':'SW START');}"
"function fmtCd(s){s=Math.max(0,s|0);let p=n=>String(n).padStart(2,'0');return s>=3600?`${p((s/3600)|0)}:${p(((s%3600)/60)|0)}:${p(s%60)}`:`${p((s/60)|0)}:${p(s%60)}`;}"
"function fmtSw(ms){let ds=((ms||0)/100)|0,p=n=>String(n).padStart(2,'0');return `${p(((ds/10)/60)|0)}:${p((ds/10)%60)}.${ds%10}`;}"
"function connWifi(){let s=document.getElementById('ss').value.trim(),p=document.getElementById('pw').value;if(s)cmd('WIFI '+s+' '+p);}"
"function mark(id,idx){let bs=document.getElementById(id).children;for(let i=0;i<bs.length;i++)bs[i].classList.toggle('on',i===idx);}"
"function upd(j){if(!j||!j.time)return;let ps=j.time.split(' '),p2=n=>String(n).padStart(2,'0');"
"document.getElementById('dt').textContent=ps[0];document.getElementById('tm').textContent=ps[1];"
"if(!tSeed&&document.activeElement.id!=='md'&&document.activeElement.id!=='mt'){document.getElementById('md').value=ps[0];document.getElementById('mt').value=ps[1];tSeed=true;}"
"curAct=j.active_alm||0;"
"let ac=document.getElementById('aslots').children;for(let i=0;i<4;i++){let a=(j.alarms&&j.alarms[i])||[8,30,0];ac[i].classList.toggle('on',i===curAct);ac[i].textContent=`闹${i+1} ${p2(a[0])}:${p2(a[1])}${a[2]?'·开':''}`;}"
"document.getElementById('meta').textContent=`闹${curAct+1} ${j.alarm} (${j.alm_en?'开':'关'}) · 温度 ${j.temp}°C`;"
"let st=sn[j.state]||'在线';if(j.state===3)st+=' · '+greet(ps[1].slice(0,2));document.getElementById('pill').textContent=st;"
"document.getElementById('dot').className=(j.state===2)?'dot ring':'dot';"
"let rb=document.getElementById('rbox');rb.classList.toggle('on',j.state===2);"
"if(j.state===2){document.getElementById('rdir').textContent=`第 ${j.step} / ${j.total} 次 · ${dn[j.dir]||'请倾斜'}`;}"
"if(document.activeElement.id!=='at')document.getElementById('at').value=j.alarm;"
"document.getElementById('ae').checked=!!j.alm_en;document.getElementById('bd').checked=!!j.btn_en;"
"let rm=j.rmode||0;mark('s-rmode',rm);curWmask=j.wmask||31;"
"document.getElementById('box-wd').classList.toggle('on',rm===1);"
"document.getElementById('box-iv').classList.toggle('on',rm===2);"
"let wc=document.getElementById('wchips').children;for(let i=0;i<7;i++)wc[i].classList.toggle('on',!!(curWmask&(1<<i)));"
"if((curAct!==lastSlotShown||document.activeElement.id!=='idays')){document.getElementById('idays').value=j.idays??2;lastSlotShown=curAct;}"
"document.getElementById('rinfo').textContent=rm===1?'按选定星期循环':(rm===2?`每隔 ${j.idays||2} 天响一次`:'每天定时响铃');"
"curCdSt=j.cd_st||0;curSwSt=j.sw_st||0;"
"document.getElementById('cdtm').textContent=fmtCd(j.cd_rem||0);"
"document.getElementById('cdgo').textContent=curCdSt===1?'暂停':'开始';"
"document.getElementById('cdbadge').textContent=curCdSt===3?'倒计时到 · 请倾斜关闭!':(curCdSt===1?'倒计时运行中':(curSwSt===1?'秒表运行中':'待机中'));"
"document.getElementById('swtm').textContent=fmtSw(j.sw_ms||0);"
"document.getElementById('swst').textContent=curSwSt===1?'计时中':(curSwSt===2?'已暂停':'待机');"
"document.getElementById('swgo').textContent=curSwSt===1?'暂停':'开始';"
"mark('s-vib',j.vib);mark('s-beep',j.beep);mark('s-btype',j.btype);mark('s-steps',Math.max(0,(j.steps||3)-1));"
"document.getElementById('ir').textContent=j.roll+'°';document.getElementById('ip').textContent=j.pitch+'°';"
"document.getElementById('wip').textContent=`${j.wifi_ssid} · ${j.wifi_ip}`;}"
"async function poll(){if(busy)return;busy=true;try{let r=await fetch('/api/status');upd(await r.json());}catch{}finally{busy=false;}}"
"poll();setInterval(poll,450);"
"</script></body></html>";

static void url_decode(char *dst, const char *src, size_t max_len)
{
    size_t di = 0;
    while (*src && di + 1 < max_len) {
        if (*src == '+') {
            dst[di++] = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            char hex[3] = {src[1], src[2], 0};
            dst[di++] = (char)strtol(hex, NULL, 16);
            src += 3;
        } else {
            dst[di++] = *src++;
        }
    }
    dst[di] = '\0';
}

static void refresh_ip_from_netdev(const char *prefer_name)
{
    (void)prefer_name;
    struct netif *nf = netif_default;
    if (!nf) nf = netif_list;
    if (nf && !ip4_addr_isany_val(*netif_ip4_addr(nf))) {
        snprintf(wifi_ip, sizeof(wifi_ip), "%s", ip4addr_ntoa(netif_ip4_addr(nf)));
    }
}

static void do_start_ap(void)
{
    wifi_state = WIFI_STATE_INIT;
    rt_wlan_disconnect();
    rt_wlan_ap_stop();
    rt_thread_mdelay(150);

    rt_err_t em = rt_wlan_set_mode(RT_WLAN_DEVICE_AP_NAME, RT_WLAN_AP);
    rt_err_t ea = rt_wlan_start_ap("Pandora-Alarm", "12345678");
    rt_kprintf("[WS] ap mode=%d start=%d\n", em, ea);
    if (ea == RT_EOK) {
        snprintf(wifi_ssid, sizeof(wifi_ssid), "Pandora-Alarm");
        snprintf(wifi_ip, sizeof(wifi_ip), "192.168.169.1");
        wifi_state = WIFI_STATE_AP_UP;
    } else {
        wifi_state = WIFI_STATE_ERR;
    }
}

static void do_connect_sta(void)
{
    wifi_state = WIFI_STATE_STA_CONNECTING;
    snprintf(wifi_ip, sizeof(wifi_ip), "0.0.0.0");
    rt_wlan_ap_stop();
    rt_wlan_disconnect();
    rt_thread_mdelay(150);

    rt_wlan_set_mode(RT_WLAN_DEVICE_STA_NAME, RT_WLAN_STATION);
    if (rt_wlan_connect(req_sta_ssid, req_sta_pass) == RT_EOK) {
        for (int i = 0; i < 30; i++) {
            rt_thread_mdelay(250);
            struct netif *nf = netif_default;
            if (!nf) nf = netif_list;
            if (nf && netif_is_link_up(nf) && !ip4_addr_isany_val(*netif_ip4_addr(nf))) {
                snprintf(wifi_ip, sizeof(wifi_ip), "%s", ip4addr_ntoa(netif_ip4_addr(nf)));
                snprintf(wifi_ssid, sizeof(wifi_ssid), "%s", req_sta_ssid);
                wifi_state = WIFI_STATE_STA_UP;
                return;
            }
        }
    }
    /* Fallback back to AP mode if router connection fails */
    do_start_ap();
}

static char http_hdr[160];
static char http_rx_buf[512];
static char http_json_buf[640];
static char http_cmd_buf[128];

static void http_send_resp(int fd, const char *ctype, const char *body, int len)
{
    int hlen = snprintf(http_hdr, sizeof(http_hdr),
        "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\nAccess-Control-Allow-Origin: *\r\n\r\n",
        ctype, len);
    send(fd, http_hdr, hlen, 0);
    int off = 0;
    while (off < len) {
        int chunk = len - off;
        if (chunk > 1024) chunk = 1024;
        int w = send(fd, body + off, chunk, 0);
        if (w <= 0) break;
        off += w;
    }
}

static void handle_http_client(int cfd)
{
    struct timeval tv = {1, 500000};
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    int n = recv(cfd, http_rx_buf, sizeof(http_rx_buf) - 1U, 0);
    if (n <= 0) {
        closesocket(cfd);
        return;
    }
    http_rx_buf[n] = '\0';

    if (strncmp(http_rx_buf, "GET /favicon.ico", 16) == 0) {
        static const char no_con[] = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
        send(cfd, no_con, sizeof(no_con) - 1U, 0);
    } else if (strncmp(http_rx_buf, "GET /api/status", 15) == 0) {
        PcRemote_FormatStatusJson(http_json_buf, sizeof(http_json_buf));
        http_send_resp(cfd, "application/json", http_json_buf, (int)strlen(http_json_buf));
    } else if (strncmp(http_rx_buf, "GET /api/cmd?c=", 15) == 0) {
        char *q = http_rx_buf + 15;
        char *sp = strchr(q, ' ');
        if (sp) *sp = '\0';
        char *amp = strchr(q, '&');
        if (amp) *amp = '\0';
        url_decode(http_cmd_buf, q, sizeof(http_cmd_buf));
        PcRemote_ExecuteRemote(http_cmd_buf, rt_tick_get());
        PcRemote_FormatStatusJson(http_json_buf, sizeof(http_json_buf));
        http_send_resp(cfd, "application/json", http_json_buf, (int)strlen(http_json_buf));
    } else {
        http_send_resp(cfd, "text/html; charset=utf-8", INDEX_HTML, (int)(sizeof(INDEX_HTML) - 1));
    }
    closesocket(cfd);
}

static void wifi_thread_entry(void *param)
{
    (void)param;
    rt_err_t e1 = rt_hw_wlan_init();
    rt_err_t e2 = (e1 == RT_EOK) ? rt_hw_wlan_wait_init_done(6000) : e1;
    rt_kprintf("[WS] init e1=%d e2=%d\n", e1, e2);
    if (e1 != RT_EOK || e2 != RT_EOK) {
        wifi_state = WIFI_STATE_ERR;
        return;
    }

    do_start_ap();

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        wifi_state = WIFI_STATE_ERR;
        return;
    }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(80);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(srv, 4) < 0) {
        closesocket(srv);
        wifi_state = WIFI_STATE_ERR;
        return;
    }

    struct timeval tv = {0, 250000};
    setsockopt(srv, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    while (1) {
        if (pending_action == 1) {
            pending_action = 0;
            do_start_ap();
        } else if (pending_action == 2) {
            pending_action = 0;
            do_connect_sta();
        }

        if (wifi_state == WIFI_STATE_STA_UP) {
            refresh_ip_from_netdev("w0");
        }

        struct sockaddr_in cli;
        socklen_t clen = sizeof(cli);
        int cfd = accept(srv, (struct sockaddr *)&cli, &clen);
        if (cfd >= 0) {
            handle_http_client(cfd);
        }
    }
}

void WifiService_Start(void)
{
    rt_thread_t t = rt_thread_create("wifi_srv", wifi_thread_entry, RT_NULL, 4096, 15, 20);
    if (t) rt_thread_startup(t);
}

void WifiService_ConnectSta(const char *ssid, const char *pass)
{
    if (!ssid || !ssid[0]) return;
    snprintf(req_sta_ssid, sizeof(req_sta_ssid), "%s", ssid);
    snprintf(req_sta_pass, sizeof(req_sta_pass), "%s", pass ? pass : "");
    pending_action = 2;
}

void WifiService_StartAp(void)
{
    pending_action = 1;
}

WifiState_t WifiService_GetState(void) { return wifi_state; }
const char* WifiService_GetIpStr(void) { return wifi_ip; }
const char* WifiService_GetSsidStr(void) { return wifi_ssid; }
