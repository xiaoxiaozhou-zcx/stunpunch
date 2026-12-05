'use strict';
'require form';
'require fs';
'require poll';
'require ui';
'require view';

var STATUS_FILE = '/var/stunnat/status.json';
var LOG_FILE = '/var/stunnat/stunnat.log';

function fmtBytes(n) {
	n = n || 0;
	if (n < 1024)
		return n + ' B';
	if (n < 1024 * 1024)
		return (n / 1024).toFixed(1) + ' KiB';
	return (n / 1024 / 1024).toFixed(2) + ' MiB';
}

function fmtAgo(ts) {
	if (!ts)
		return '-';
	var d = Math.floor(Date.now() / 1000) - ts;
	if (d < 5)
		return '刚刚';
	if (d < 60)
		return '%d 秒前'.format(d);
	if (d < 3600)
		return '%d 分钟前'.format(Math.floor(d / 60));
	return '%d 小时前'.format(Math.floor(d / 3600));
}

function natBadge(nat) {
	var cls = 'cbi-button cbi-button-apply';
	var color = '#2e7d32';

	if (!nat)
		return E('span', { 'style': 'font-weight:bold' }, '未检测');

	switch (nat.type) {
	case 'none':
	case 'full_cone':
		color = '#2e7d32';
		break;
	case 'cone':
		color = '#e65100';
		break;
	case 'symmetric':
	case 'blocked':
		color = '#b71c1c';
		break;
	default:
		color = '#555';
	}

	return E('span', {
		'style': ('font-weight:bold;color:%s;border:1px solid %s;'
			+ 'border-radius:4px;padding:2px 8px').format(color, color)
	}, nat.type_text || nat.type || '未知');
}

/* small helper: replace the children of a node */
function domContent(node, child) {
	while (node.firstChild)
		node.removeChild(node.firstChild);
	node.appendChild(child);
}

function stateLabel(state) {
	switch (state) {
	case 'ok':
		return E('span', { 'style': 'color:#2e7d32;font-weight:bold' }, '正常');
	case 'warn':
		return E('span', { 'style': 'color:#e65100;font-weight:bold' }, '告警');
	case 'error':
		return E('span', { 'style': 'color:#b71c1c;font-weight:bold' }, '错误');
	default:
		return E('span', { 'style': 'color:#777' }, '未运行');
	}
}

return view.extend({

	renderStatus: function () {
		var node = E('div', { 'class': 'cbi-section', 'id': 'stunnat-status' },
			[ E('p', {}, [ _('正在加载状态…') ]) ]);

		poll.add(L.bind(this.updateStatus, this, node), 5);
		window.setTimeout(L.bind(this.updateStatus, this, node), 100);
		return node;
	},

	updateStatus: function (node) {
		return fs.read_direct(STATUS_FILE, 'json').then(L.bind(function (st) {
			domContent(node, this.renderStatusContent(st));
		}, this)).catch(function () {
			domContent(node, E('div', {}, [
				E('p', { 'style': 'color:#b71c1c' },
					[ _('无法读取状态文件，服务可能未启动。') ]),
				E('p', {}, [ _('请在下方“基本设置”中启用服务并点击“保存并应用”。') ])
			]));
		});
	},

	renderStatusContent: function (st) {
		var nat = st.nat || {};
		var rules = st.rules || [];
		var rows = [];

		for (var i = 0; i < rules.length; i++) {
			var r = rules[i];
			rows.push(E('tr', { 'class': 'tr' }, [
				E('td', { 'class': 'td' }, [ r.name || '-' ]),
				E('td', { 'class': 'td' }, [ (r.proto || 'udp').toUpperCase() ]),
				E('td', { 'class': 'td' }, [ String(r.listen_port) ]),
				E('td', { 'class': 'td' }, [ '%s:%d'.format(r.target_host, r.target_port) ]),
				E('td', { 'class': 'td' }, [
					r.mapped_port ?
						E('strong', {}, [ '%s:%d'.format(r.mapped_ip, r.mapped_port) ]) :
						E('span', { 'style': 'color:#999' }, [ '-' ])
				]),
				E('td', { 'class': 'td' }, [ stateLabel(r.state) ]),
				E('td', { 'class': 'td' }, [ fmtAgo(r.last_keepalive) ]),
				E('td', { 'class': 'td' }, [
					'入 %s / 出 %s'.format(fmtBytes(r.bytes_in), fmtBytes(r.bytes_out))
				]),
				E('td', { 'class': 'td' }, [
					r.last_error ? E('span', { 'style': 'color:#b71c1c' }, [ r.last_error ]) : '-'
				])
			]));
		}

		var buttons = E('div', { 'style': 'margin:10px 0;display:flex;gap:8px;flex-wrap:wrap' }, [
			E('button', {
				'class': 'cbi-button cbi-button-apply',
				'click': ui.createHandlerFn(this, 'handleService', 'restart')
			}, [ _('重启服务') ]),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleService', 'stop')
			}, [ _('停止服务') ]),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleService', 'start')
			}, [ _('启动服务') ]),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleNatTest')
			}, [ _('重新检测 NAT') ]),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleShowLog')
			}, [ _('查看日志') ])
		]);

		return E('div', {}, [
			E('h3', {}, [ _('运行状态') ]),
			E('p', {}, [
				E('span', { 'style': 'margin-right:16px' }, [
					_('NAT 类型：'), natBadge(nat)
				]),
				E('span', { 'style': 'margin-right:16px' }, [
					_('公网地址：'),
					E('strong', {}, [ nat.public_ip ? '%s:%d'.format(nat.public_ip, nat.public_port) : '-' ])
				]),
				E('span', {}, [
					_('检测时间：'), fmtAgo(nat.tested_at)
				])
			]),
			E('p', { 'style': 'color:#666' }, [ nat.detail || '' ]),
			buttons,
			E('div', { 'class': 'table-wrapper' }, [
				E('table', { 'class': 'table cbi-section-table' }, [
					E('tr', { 'class': 'tr table-titles' }, [
						E('th', { 'class': 'th' }, [ _('名称') ]),
						E('th', { 'class': 'th' }, [ _('协议') ]),
						E('th', { 'class': 'th' }, [ _('监听端口') ]),
						E('th', { 'class': 'th' }, [ _('目标') ]),
						E('th', { 'class': 'th' }, [ _('公网映射地址') ]),
						E('th', { 'class': 'th' }, [ _('状态') ]),
						E('th', { 'class': 'th' }, [ _('最近保活') ]),
						E('th', { 'class': 'th' }, [ _('流量') ]),
						E('th', { 'class': 'th' }, [ _('错误') ])
					])
				].concat(rows))
			])
		]);
	},

	handleService: function (action) {
		return fs.exec('/etc/init.d/stunnat', [ action ]).then(function (res) {
			ui.addNotification(null, E('p', {}, [
				_('命令 "%s" 已执行。').format(action)
			]), 'info');
			return res;
		}).catch(function (e) {
			ui.addNotification(null, E('p', {}, [
				_('执行失败：%s').format(e.message)
			]), 'warning');
		});
	},

	handleNatTest: function () {
		return fs.exec('/usr/bin/stunnat', [ '--nat-test', '--json' ]).then(function (res) {
			var out = (res && res.stdout) ? res.stdout.trim() : '';
			var body;

			try {
				var nat = JSON.parse(out);
				body = E('div', {}, [
					E('p', {}, [ _('NAT 类型：'), E('strong', {}, [ nat.type_text || nat.type ]) ]),
					E('p', {}, [ _('公网地址：%s:%d').format(nat.public_ip, nat.public_port) ]),
					E('p', {}, [ _('STUN 服务器：%s').format(nat.server) ]),
					E('p', {}, [ nat.detail || '' ])
				]);
			} catch (e) {
				body = E('pre', {}, [ out || _('检测失败，请查看日志。') ]);
			}
			ui.showModal(_('NAT 类型检测'), [ body, E('div', { 'class': 'right' }, [
				E('button', {
					'class': 'cbi-button',
					'click': ui.hideModal
				}, [ _('关闭') ])
			]) ]);
		}).catch(function (e) {
			ui.addNotification(null, E('p', {}, [
				_('检测失败：%s').format(e.message)
			]), 'warning');
		});
	},

	handleShowLog: function () {
		return fs.read_direct(LOG_FILE, 'text').then(function (data) {
			var lines = (data || '').trim().split(/\n/);
			var tail = lines.slice(-300).join('\n');
			ui.showModal(_('运行日志（最近 300 行）'), [
				E('pre', {
					'style': 'max-height:60vh;overflow:auto;font-size:12px;'
						+ 'white-space:pre-wrap;word-break:break-all'
				}, [ tail || _('暂无日志') ]),
				E('div', { 'class': 'right' }, [
					E('button', {
						'class': 'cbi-button',
						'click': ui.hideModal
					}, [ _('关闭') ])
				])
			]);
		}).catch(function (e) {
			ui.addNotification(null, E('p', {}, [
				_('读取日志失败：%s').format(e.message)
			]), 'warning');
		});
	},

	render: function () {
		var m, s, o;

		m = new form.Map('stunnat', _('STUN 穿透'),
			_('基于 STUN 协议的端口穿透（功能对齐 Lucky 的 STUN 内网穿透模块）。'
				+ '通过 STUN 发现 NAT 映射的公网地址并周期保活，将映射端口的流量'
				+ '转发到内网服务。需要 NAT 类型为全锥形（NAT1）才能被外部主动访问，'
				+ '对称型（NAT4）网络下不可用。'));

		s = m.section(form.NamedSection, 'global', 'stunnat', _('基本设置'));
		s.addremove = false;

		o = s.option(form.Flag, 'enabled', _('启用服务'));
		o.default = '0';

		o = s.option(form.Value, 'stun_server', _('STUN 服务器'),
			_('用于发现公网映射地址，可填写 IP 或域名。'));
		o.default = 'stun.qq.com';
		o.placeholder = 'stun.qq.com';
		o.rmempty = false;

		o = s.option(form.Value, 'stun_port', _('STUN 端口'));
		o.datatype = 'port';
		o.default = '3478';
		o.rmempty = false;

		o = s.option(form.Value, 'stun_server2', _('备用 STUN 服务器'),
			_('用于检测对称型 NAT：两次探测映射不同即为对称型。需与主服务器'
				+ '为不同 IP 或不同端口，可留空（留空时无法区分对称型）。'));
		o.optional = true;
		o.placeholder = 'stun.miwifi.com';

		o = s.option(form.Value, 'stun_port2', _('备用 STUN 端口'));
		o.datatype = 'port';
		o.default = '3478';
		o.optional = true;

		o = s.option(form.Value, 'interval', _('保活间隔（秒）'),
			_('每隔该时间在穿透通道上发送 STUN 请求，保持 NAT 映射不被回收。'));
		o.datatype = 'uinteger';
		o.default = '25';
		o.placeholder = '25';
		o.rmempty = false;

		o = s.option(form.Value, 'nat_interval', _('NAT 检测间隔（秒）'));
		o.datatype = 'uinteger';
		o.default = '1800';
		o.placeholder = '1800';

		o = s.option(form.Value, 'max_peers', _('UDP 规则最大对端数'),
			_('每条 UDP 规则同时服务的最大外部对端数量，超出时淘汰最久未活动的。'));
		o.datatype = 'uinteger';
		o.default = '16';
		o.placeholder = '16';

		o = s.option(form.Value, 'max_conns', _('TCP 规则最大连接数'),
			_('每条 TCP 规则同时转发的最大连接数量（TCP 穿透为实验性功能）。'));
		o.datatype = 'uinteger';
		o.default = '16';
		o.placeholder = '16';

		o = s.option(form.Flag, 'firewall_auto', _('防火墙自动放行'),
			_('自动添加 nftables 规则，放行穿透通道监听端口。仅当本机是'
				+ '主路由时需要；若上游路由已做端口映射可关闭。'));
		o.default = '1';

		s = m.section(form.TableSection, 'mapping', _('穿透规则'),
			_('每条规则占用一个“穿透通道监听端口”，外部访问映射到的公网'
				+ '地址:端口时，流量会被转发到目标地址。同一端口的 UDP 与 TCP '
				+ '无法共享映射，请分别建立规则。'));
		s.addremove = true;
		s.anonymous = true;
		s.sortable = true;

		o = s.option(form.Value, 'name', _('名称'));
		o.placeholder = 'nas-web';
		o.rmempty = false;

		o = s.option(form.Flag, 'enabled', _('启用'));
		o.default = '1';

		o = s.option(form.ListValue, 'proto', _('协议'));
		o.value('udp', 'UDP');
		o.value('tcp', 'TCP（实验性）');
		o.default = 'udp';

		o = s.option(form.Value, 'listen_port', _('穿透通道监听端口'),
			_('本机未被占用的端口，建议大于 10240；多条规则之间不可重复。'));
		o.datatype = 'port';
		o.placeholder = '20000';
		o.rmempty = false;

		o = s.option(form.Value, 'target_host', _('目标地址'),
			_('内置转发目标，IP 或域名（不含协议前缀）。'));
		o.placeholder = '192.168.1.100';
		o.rmempty = false;

		o = s.option(form.Value, 'target_port', _('目标端口'));
		o.datatype = 'port';
		o.placeholder = '80';
		o.rmempty = false;

		return E([], [ m.render(), this.renderStatus() ]);
	}
});
