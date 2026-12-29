#pragma once

// Local-only, no scripts or external resources. The form works in a captive web view.
namespace xm::portal {
constexpr char pageStart[] = R"html(<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>小喵机配网</title>
<style>
*{box-sizing:border-box}body{background:#101d34;color:#fff5de;margin:0;
font:16px/1.5 system-ui,sans-serif}main{max-width:29rem;margin:auto;padding:24px 18px}
h1{font-size:26px;margin:2px 0}small,legend{color:#83e5d5;font-weight:650}
p{font-size:14px;color:#c3d5e7;margin:6px 0 16px}fieldset{background:#1c304b;
border:1px solid #38536f;border-radius:16px;margin:20px 0;padding:10px 16px 14px;min-width:0}
label{display:block;margin:6px 0;font-size:15px}input,button{font:inherit;font-size:16px;
width:100%;border:1px solid #537491;border-radius:9px;padding:10px;margin:4px 0 6px;
background:#101d34;color:inherit}input:focus{outline:2px solid #83e5d5}
input[type=checkbox]{width:18px;height:18px;vertical-align:middle;margin:0 5px 2px 0}
button{background:#ffcd64;color:#101d34;font-weight:700;border:0;padding:13px;cursor:pointer}
aside{border-left:4px solid #ffcd64;background:#253d58;padding:14px;margin:16px 0}
</style>)html";
constexpr char pageHeading[] = R"html(</head><body><main>
<small>遗迹传说 · NEXT</small><h1>小喵机配网</h1>)html";
constexpr char formBody[] = R"html(
<p>填写掌机要连接的 2.4 GHz 网络。测试成功后，掌机会保存设置并关闭热点。</p>
<form action="/save" method="post" autocomplete="off" autocapitalize="none" spellcheck="false">
<input type="hidden" name="token" value="@TOKEN@">
<fieldset><legend>无线网络</legend>
<label>Wi-Fi 名称<input name="ssid" value="@SSID@" required maxlength="32" placeholder="路由器的 Wi-Fi 名称"></label>
<label>Wi-Fi 密码<input type="password" name="wifi" autocomplete="new-password" maxlength="64"></label>
<label><input type="checkbox" name="open" value="1">这是无密码的开放网络</label>
</fieldset>
<fieldset><legend>游戏服务器</legend>
<label>地址<input name="host" value="@HOST@" required maxlength="63" placeholder="例如 192.168.1.10"></label>
<label>端口<input name="port" type="number" min="1" max="65535" required inputmode="numeric" value="@PORT@"></label>
<label>游戏账号<input name="account" value="@USER@" minlength="2" maxlength="16" required></label>
<label>游戏口令<input type="password" autocomplete="new-password" name="password" maxlength="96"></label>
</fieldset>
<p>Wi-Fi 名称不变时，密码可留空沿用。服务器地址、端口和账号都不变时，游戏口令也可留空沿用。</p>
<button type="submit">测试 Wi-Fi 并保存</button>
<p>请使用专用测试账号。游戏登录和注册在掌机上完成。</p>
</form>)html";
} // namespace xm::portal
