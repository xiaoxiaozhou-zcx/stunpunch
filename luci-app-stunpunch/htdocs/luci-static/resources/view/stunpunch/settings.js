'use strict';
'require view';
'require form';

return view.extend({
	render: function() {
		var m, s, o;

		m = new form.Map('stunpunch',
			_('STUN Punch - Settings'),
			_('Global settings for the STUN traversal daemon.'));

		s = m.section(form.TypedSection, 'global', _('General'));
		s.anonymous = true;

		o = s.option(form.Flag, 'enabled', _('Enable STUN Punch'));
		o.default = '0';
		o.rmempty = false;

		o = s.option(form.TextValue, 'stun_server_raw', _('STUN Servers'));
		o.rows = 6;
		o.placeholder = 'stun.miwifi.com:3478\nstun.cloudflare.com:3478';
		o.description = _('Paste one or more servers, one per line or separated by spaces/commas. Format host:port. They are tried in order; at least two are needed to tell symmetric NAT apart.');

		o = s.option(form.Value, 'interval', _('Keepalive Interval (seconds)'));
		o.datatype = 'range(5,300)';
		o.default = '25';
		o.description = _('How often the mapping is refreshed. Lower values survive shorter NAT timeouts but generate more traffic.');

		o = s.option(form.Value, 'nat_interval', _('NAT Re-detection Interval (seconds)'));
		o.datatype = 'uinteger';
		o.default = '1800';

		o = s.option(form.Value, 'max_peers', _('Max UDP Peers per Rule'));
		o.datatype = 'range(1,64)';
		o.default = '16';

		o = s.option(form.Value, 'max_conns', _('Max TCP Connections per Rule'));
		o.datatype = 'range(1,64)';
		o.default = '8';

		o = s.option(form.Flag, 'firewall_auto', _('Automatic Firewall Rules'));
		o.default = '1';
		o.description = _('Accept the channel ports in the firewall automatically. The rules are added through UCI and removed again when the service stops.');

		return m.render();
	}
});
