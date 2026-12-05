'use strict';
'require view';
'require fs';
'require poll';

var STATUS_PATH = '/var/run/stunpunch/status.json';

function fmtBytes(n) {
	if (n < 1024) return n + ' B';
	if (n < 1048576) return (n / 1024).toFixed(1) + ' KiB';
	if (n < 1073741824) return (n / 1048576).toFixed(1) + ' MiB';
	return (n / 1073741824).toFixed(2) + ' GiB';
}

function fmtUptime(s) {
	if (!s || s <= 0) return '-';
	var d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600),
	    m = Math.floor((s % 3600) / 60);
	return (d ? d + 'd ' : '') + h + 'h ' + m + 'm';
}

return view.extend({
	load: function() {
		return fs.read(STATUS_PATH).catch(function() { return null; });
	},

	render: function(raw) {
		var self = this;

		var natBox = E('div', { 'class': 'cbi-section-descr' },
			_('Loading...'));

		var table = E('table', { 'class': 'table cbi-section-table' }, [
			E('tr', { 'class': 'tr table-titles' }, [
				E('th', { 'class': 'th' }, _('Rule')),
				E('th', { 'class': 'th' }, _('Protocol')),
				E('th', { 'class': 'th' }, _('Channel Port')),
				E('th', { 'class': 'th' }, _('External Address')),
				E('th', { 'class': 'th' }, _('LAN Target')),
				E('th', { 'class': 'th' }, _('Status')),
				E('th', { 'class': 'th' }, _('Uptime')),
				E('th', { 'class': 'th' }, _('Traffic (in/out)'))
			])
		]);

		function update(data) {
			while (table.children.length > 1)
				table.removeChild(table.lastChild);

			if (!data) {
				natBox.textContent = _('Daemon is not running or no status available. ' +
					'Check that the service is enabled in Settings.');
				return;
			}

			var warn = (data.nat_type_en === 'Symmetric NAT')
				? _(' Warning: Symmetric NAT detected. STUN punching usually does NOT work in this network.')
				: (data.nat_type_en === 'UDP blocked'
					? _(' Warning: UDP is blocked on this network.')
					: '');

			natBox.textContent = _('NAT type: %s').format(data.nat_type) +
				' | ' + _('Public IP: %s').format(data.public_ip) +
				' | ' + _('Updated: %s').format(new Date(data.updated * 1000).toLocaleString()) +
				warn;

			if (!data.rules || !data.rules.length) {
				table.appendChild(E('tr', { 'class': 'tr placeholder' }, [
					E('td', { 'class': 'td', 'colspan': 8 },
						_('No punch rules configured yet. Add one in the Punch Rules tab.'))
				]));
				return;
			}

			data.rules.forEach(function(r) {
				table.appendChild(E('tr', { 'class': 'tr' }, [
					E('td', { 'class': 'td' }, r.name),
					E('td', { 'class': 'td' }, r.proto.toUpperCase()),
					E('td', { 'class': 'td' }, String(r.channel_port)),
					E('td', { 'class': 'td' }, r.external),
					E('td', { 'class': 'td' }, r.target),
					E('td', { 'class': 'td' }, r.online
						? E('span', { 'style': 'color:green;font-weight:bold' }, _('Online'))
						: E('span', { 'style': 'color:red;font-weight:bold' }, _('Offline'))),
					E('td', { 'class': 'td' }, fmtUptime(r.uptime)),
					E('td', { 'class': 'td' },
						fmtBytes(r.bytes_in) + ' / ' + fmtBytes(r.bytes_out))
				]));
			});
		}

		update(self.parse(raw));

		poll.add(function() {
			return fs.read(STATUS_PATH).then(function(res) {
				update(self.parse(res));
			}).catch(function() {
				update(null);
			});
		}, 5);

		return E('div', {}, [
			E('h2', {}, _('STUN Punch')),
			E('div', { 'class': 'cbi-section-descr' },
				_('Keeps the NAT mapping alive via STUN and relays traffic from the external port to your LAN service. ' +
				  'Works only behind cone NAT; Symmetric NAT cannot be punched.')),
			natBox,
			E('div', { 'class': 'cbi-section' }, table)
		]);
	},

	parse: function(raw) {
		if (!raw) return null;
		try { return JSON.parse(raw); }
		catch (e) { return null; }
	},

	handleSaveApply: null,
	handleSave: null,
	handleReset: null
});
