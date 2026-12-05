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

		o = s.option(form.DynamicList, 'stun_server', _('STUN Servers'));
		o.datatype = 'hostport';
		o.placeholder = 'stun.example.com:3478';
		o.description = _('STUN servers used to hold mappings and detect the NAT type, tried in order.');

		o = s.option(form.Value, 'interval', _('Keepalive Interval (seconds)'));
		o.datatype = 'uinteger';
		o.default = '25';
		o.description = _('How often the NAT mapping is refreshed. Lower values are more stable but use more traffic.');

		o = s.option(form.Flag, 'auto_firewall', _('Auto Firewall'));
		o.default = '1';
		o.description = _('Automatically accept the discovered external port on WAN (fw4/nftables).');

		return m.render();
	}
});
