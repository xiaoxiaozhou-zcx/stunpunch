'use strict';
'require view';
'require fs';
'require poll';
'require ui';

var STATUS_FILE = '/var/run/stunpunch/status.json';
var LOG_FILE = '/var/log/stunpunch.log';

function fmtBytes(n) {
	n = n || 0;
	if (n < 1024)
		return n + ' B';
	if (n < 1048576)
		return (n / 1024).toFixed(1) + ' KiB';
	if (n < 1073741824)
		return (n / 1048576).toFixed(1) + ' MiB';
	return (n / 1073741824).toFixed(2) + ' GiB';
}

function fmtKb(n) {
	n = n || 0;
	if (!n)
		return '-';
	if (n < 1024)
		return n + ' KiB';
	return (n / 1024).toFixed(1) + ' MiB';
}

function fmtAgo(ts) {
	if (!ts)
		return '-';

	var d = Math.floor(Date.now() / 1000) - ts;

	if (d < 0)
		return '-';
	if (d < 5)
		return _('just now');
	if (d < 60)
		return _('%d seconds ago').format(d);
	if (d < 3600)
		return _('%d minutes ago').format(Math.floor(d / 60));
	if (d < 86400)
		return _('%d hours ago').format(Math.floor(d / 3600));
	return _('%d days ago').format(Math.floor(d / 86400));
}

function fmtDuration(sec) {
	sec = Math.max(0, parseInt(sec, 10) || 0);

	var days = Math.floor(sec / 86400);
	var hours = Math.floor((sec % 86400) / 3600);
	var mins = Math.floor((sec % 3600) / 60);

	if (days)
		return _('%d days %d hours').format(days, hours);
	if (hours)
		return _('%d hours %d minutes').format(hours, mins);
	if (mins)
		return _('%d minutes').format(mins);
	return _('%d seconds').format(sec);
}

function stateBadge(state) {
	switch (state) {
	case 'ok':
		return E('span', { 'style': 'color:#2e7d32;font-weight:bold' }, _('online'));
	case 'warn':
		return E('span', { 'style': 'color:#e65100;font-weight:bold' }, _('warning'));
	case 'error':
		return E('span', { 'style': 'color:#b71c1c;font-weight:bold' }, _('error'));
	default:
		return E('span', { 'style': 'color:#777' }, _('down'));
	}
}

function natBadge(nat) {
	var color = '#555';

	if (!nat || !nat.type)
		return E('span', {}, _('not detected'));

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
	}

	return E('span', {
		'style': 'font-weight:bold;color:%s;border:1px solid %s;border-radius:4px;padding:2px 8px'
			.format(color, color)
	}, nat.type_text || nat.type);
}

function pill(text, color) {
	return E('span', {
		'style': 'display:inline-block;margin:0 8px 6px 0;padding:3px 10px;border-radius:4px;' +
			'border:1px solid %s;color:%s;background:#fff;font-size:13px'.format(color, color)
	}, text || '-');
}

function infoRow(label, value) {
	return E('div', { 'style': 'margin:7px 0;font-size:14px' }, [
		E('span', { 'style': 'color:#666;display:inline-block;min-width:7.5em' }, [ label ]),
		E('span', {}, [ value ])
	]);
}

function summaryCard(title, children) {
	return E('div', {
		'style': 'border:1px solid #d8dde3;border-radius:6px;background:#fff;padding:16px 18px;' +
			'box-shadow:0 1px 2px rgba(0,0,0,.04)'
	}, [
		E('div', { 'style': 'font-size:15px;font-weight:600;margin-bottom:10px;color:#333' }, [ title ])
	].concat(children));
}

function renderSummary(status) {
	var system = status.system || {};
	var network = status.network || {};
	var totals = status.totals || {};
	var rules = status.rules || [];
	var tcp = totals.tcp_conns || 0;
	var udp = totals.udp_peers || 0;
	var upnp = totals.upnp_mapped || 0;
	var online = totals.online || 0;
	var totalIn = totals.bytes_in || 0;
	var totalOut = totals.bytes_out || 0;

	if (!totals.rules)
		totals.rules = rules.length;
	if (!tcp)
		rules.forEach(function(r) { tcp += (r.conns || 0); });
	if (!udp)
		rules.forEach(function(r) { udp += (r.peers || 0); });
	if (!upnp)
		rules.forEach(function(r) { if (r.upnp && r.upnp.state === 'mapped') upnp++; });
	if (!online)
		rules.forEach(function(r) { if (r.state === 'ok') online++; });
	if (!totalIn)
		rules.forEach(function(r) { totalIn += (r.bytes_in || 0); });
	if (!totalOut)
		rules.forEach(function(r) { totalOut += (r.bytes_out || 0); });

	var ipv6 = (network.ipv6 || []).filter(function(a) { return a; });
	var ipv4 = (network.ipv4 || []).filter(function(a) { return a; });

	var left = summaryCard(_('Runtime and Resource Usage'), [
		E('div', {}, [
			pill(_('Running (PID %d)').format(status.pid || 0), '#2e7d32'),
			pill(system.nftables ? _('nftables ready') : _('nftables unavailable'),
				system.nftables ? '#2e7d32' : '#9e9e9e'),
			pill(upnp ? _('UPnP mapped: %d').format(upnp) : _('UPnP not mapped'),
				upnp ? '#1565c0' : '#9e9e9e')
		]),
		infoRow(_('Resident memory:'), fmtKb(system.rss_kb)),
		infoRow(_('Virtual memory:'), fmtKb(system.vsz_kb)),
		infoRow(_('Concurrent connections:'), '%d TCP / %d UDP'.format(tcp, udp)),
		infoRow(_('Cumulative traffic:'), '%s in / %s out'.format(fmtBytes(totalIn), fmtBytes(totalOut))),
		infoRow(_('Uptime:'), fmtDuration(status.uptime || 0))
	]);

	var right = summaryCard(_('Network Addresses and Statistics'), [
		infoRow(_('IPv6:'), ipv6.length ? ipv6.join(', ') : '-'),
		infoRow(_('IPv4:'), ipv4.length ? ipv4.join(', ') : '-'),
		infoRow('WAN:', network.wan || (status.nat && status.nat.public_ip) || '-'),
		infoRow(_('Enabled:'),
			_('%d rules · %d UPnP mappings · %d online')
				.format(totals.rules || 0, upnp, online))
	]);

	return E('div', {
		'style': 'display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:16px;margin-bottom:16px'
	}, [ left, right ]);
}

function replaceContent(node, child) {
	while (node.firstChild)
		node.removeChild(node.firstChild);
	node.appendChild(child);
}

return view.extend({
	render: function() {
		var container = E('div', { 'id': 'stunpunch-status', 'class': 'cbi-section' },
			E('p', {}, _('Loading status…')));

		window.setTimeout(L.bind(this.update, this, container), 50);
		poll.add(L.bind(this.update, this, container), 5);

		return E('div', {}, [
			E('h2', {}, _('STUN Punch')),
			E('p', { 'class': 'cbi-section-descr' }, [
				_('The daemon keeps a NAT mapping alive through STUN and relays traffic from the discovered public port to a LAN service. It only works behind cone NAT; symmetric NAT cannot be punched.')
			]),
			container
		]);
	},

	update: function(container) {
		var self = this;

		if (!container)
			return Promise.resolve();

		return fs.read_direct(STATUS_FILE, 'json').then(function(status) {
			replaceContent(container, self.renderStatus(status || {}));
		}).catch(function() {
			replaceContent(container, E('div', {}, [
				E('p', { 'style': 'color:#b71c1c' }, [
					_('Cannot read the status file - the service is probably not running.')
				]),
				E('p', {}, [
					_('Enable the service in Settings and press "Save & Apply".')
				])
			]));
		});
	},

	renderStatus: function(status) {
		var nat = status.nat || {};
		var rules = status.rules || [];
		var rows = [];

		for (var i = 0; i < rules.length; i++) {
			(function(r) {
				var upnp = r.upnp || {};
				var upnpCell = '-';

				if (upnp.enabled) {
					var upnpState = upnp.state || 'idle';
					var upnpColor = upnpState === 'mapped' ? '#2e7d32'
						: (upnpState === 'error' ? '#b71c1c' : '#e65100');
					upnpCell = E('span', {}, [
						E('span', { 'style': 'color:%s;font-weight:bold'.format(upnpColor) }, [
							_(upnpState)
						]),
						upnp.external_port
							? E('br', {}, [])
							: '',
						upnp.external_port
							? E('span', { 'style': 'font-size:12px;color:#555' }, [
								'%s:%d'.format(upnp.external_ip || '?', upnp.external_port)
							])
							: ''
					]);
				}

				rows.push(E('tr', { 'class': 'tr' }, [
					E('td', { 'class': 'td' }, [ r.name || '-' ]),
					E('td', { 'class': 'td' }, [ (r.proto || 'udp').toUpperCase() ]),
					E('td', { 'class': 'td' }, [ String(r.listen_port) ]),
					E('td', { 'class': 'td' }, [ '%s:%d'.format(r.target_host, r.target_port) ]),
					E('td', { 'class': 'td' }, [
						r.mapped_port
							? E('strong', {}, [ '%s:%d'.format(r.mapped_ip || '?', r.mapped_port) ])
							: E('span', { 'style': 'color:#999' }, [ '-' ])
					]),
					E('td', { 'class': 'td' }, [
						r.mapped_via === 'upnp'
							? E('span', { 'style': 'color:#1565c0;font-weight:bold' }, [ 'UPnP' ])
							: (r.mapped_via === 'stun'
								? E('span', { 'style': 'color:#2e7d32;font-weight:bold' }, [ 'STUN' ])
								: E('span', { 'style': 'color:#999' }, [ '-' ]))
					]),
					E('td', { 'class': 'td' }, [ upnpCell ]),
					E('td', { 'class': 'td' }, [ stateBadge(r.state) ]),
					E('td', { 'class': 'td' }, [ fmtAgo(r.last_keepalive) ]),
					E('td', { 'class': 'td' }, [
						'%s / %s'.format(fmtBytes(r.bytes_in), fmtBytes(r.bytes_out))
					]),
					E('td', { 'class': 'td' }, [
						(r.last_error || (upnp.last_error && upnp.last_error.length))
							? E('span', { 'style': 'color:#b71c1c' }, [
								r.last_error || upnp.last_error
							])
							: '-'
					])
				]));
			})(rules[i]);
		}

		var buttons = E('div', { 'style': 'margin:14px 0;display:flex;gap:8px;flex-wrap:wrap' }, [
			E('button', {
				'class': 'cbi-button cbi-button-apply',
				'click': ui.createHandlerFn(this, 'handleService', 'restart')
			}, _('Start / Reload')),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleService', 'stop')
			}, _('Stop Service')),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleNatTest')
			}, _('Detect NAT Type')),
			E('button', {
				'class': 'cbi-button cbi-button-neutral',
				'click': ui.createHandlerFn(this, 'handleShowLog')
			}, _('View Log'))
		]);

		var publicAddr = nat.public_ip
			? '%s:%d'.format(nat.public_ip, nat.public_port)
			: '-';

		return E('div', {}, [
			renderSummary(status),
			E('p', {}, [
				E('span', { 'style': 'margin-right:16px' }, [
					_('NAT type:'), ' ', natBadge(nat)
				]),
				E('span', { 'style': 'margin-right:16px' }, [
					_('Public address:'), ' ', E('strong', {}, [ publicAddr ])
				]),
				E('span', { 'style': 'margin-right:16px' }, [
					_('Detected:'), ' ', fmtAgo(nat.tested_at)
				]),
				E('span', {}, [ nat.server ? _('via %s').format(nat.server) : '' ])
			]),
			E('p', { 'style': 'color:#666' }, [ nat.detail || '' ]),
			buttons,
			E('div', { 'class': 'table-wrapper' }, [
				E('table', { 'class': 'table cbi-section-table' }, [
					E('tr', { 'class': 'tr table-titles' }, [
						E('th', { 'class': 'th' }, _('Name')),
						E('th', { 'class': 'th' }, _('Protocol')),
						E('th', { 'class': 'th' }, _('Channel port')),
						E('th', { 'class': 'th' }, _('LAN target')),
						E('th', { 'class': 'th' }, _('Public mapping')),
						E('th', { 'class': 'th' }, _('Mapping via')),
						E('th', { 'class': 'th' }, 'UPnP'),
						E('th', { 'class': 'th' }, _('State')),
						E('th', { 'class': 'th' }, _('Last keepalive')),
						E('th', { 'class': 'th' }, _('In / Out')),
						E('th', { 'class': 'th' }, _('Last error'))
					])
				].concat(rows))
			])
		]);
	},

	handleService: function(action) {
		var self = this;

		return fs.exec('/etc/init.d/stunpunch', [ action ]).then(function() {
			ui.addNotification(null, E('p', {}, [
				_('Command "%s" executed.').format(action)
			]), 'info');
			return self.update(document.getElementById('stunpunch-status'));
		}).catch(function(e) {
			ui.addNotification(null, E('p', {}, [
				_('Command failed: %s').format(e.message)
			]), 'warning');
		});
	},

	handleNatTest: function() {
		var self = this;

		return fs.exec('/usr/sbin/stunpunchd', [ '--nat-test', '--json' ]).then(function(res) {
			var output = (res && res.stdout) ? res.stdout.trim() : '';
			var body;

			try {
				var nat = JSON.parse(output);
				body = E('div', {}, [
					E('p', {}, [ _('NAT type:'), ' ', E('strong', {}, [ nat.type_text || nat.type ]) ]),
					E('p', {}, [ _('Public address: %s').format('%s:%d'.format(nat.public_ip, nat.public_port)) ]),
					E('p', {}, [ _('STUN server: %s').format(nat.server) ]),
					E('p', {}, [ nat.detail || '' ])
				]);
			} catch (e) {
				body = E('pre', {}, [ output || _('Detection failed, check the log.') ]);
			}

			ui.showModal(_('NAT type detection'), [
				body,
				E('div', { 'class': 'right' }, [
					E('button', { 'class': 'cbi-button', 'click': ui.hideModal }, _('Close'))
				])
			]);

			return self.update(document.getElementById('stunpunch-status'));
		}).catch(function(e) {
			ui.addNotification(null, E('p', {}, [
				_('Detection failed: %s').format(e.message)
			]), 'warning');
		});
	},

	handleShowLog: function() {
		return fs.read_direct(LOG_FILE, 'text').then(function(data) {
			var lines = (data || '').trim().split(/\n/);
			var tail = lines.slice(-300).join('\n');

			ui.showModal(_('Log (last 300 lines)'), [
				E('pre', {
					'style': 'max-height:60vh;overflow:auto;font-size:12px;white-space:pre-wrap;word-break:break-all'
				}, [ tail || _('no log yet') ]),
				E('div', { 'class': 'right' }, [
					E('button', { 'class': 'cbi-button', 'click': ui.hideModal }, _('Close'))
				])
			]);
		}).catch(function(e) {
			ui.addNotification(null, E('p', {}, [
				_('Cannot read the log: %s').format(e.message)
			]), 'warning');
		});
	},

	handleSaveApply: null,
	handleSave: null,
	handleReset: null
});
