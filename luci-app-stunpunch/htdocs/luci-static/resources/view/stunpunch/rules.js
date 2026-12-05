'use strict';
'require view';
'require form';

return view.extend({
	render: function() {
		var m, s, o;

		m = new form.Map('stunpunch',
			_('STUN Punch - Punch Rules'),
			_('Each rule punches one channel through the NAT and (optionally) relays it to a LAN service. ' +
			  'The channel port must be unused and is recommended to be above 10240.'));

		s = m.section(form.TypedSection, 'rule', _('Rules'));
		s.anonymous = true;
		s.addremove = true;
		s.sortable = true;

		o = s.option(form.Flag, 'enabled', _('Enabled'));
		o.default = '0';
		o.rmempty = false;

		o = s.option(form.Value, 'name', _('Rule Name'));
		o.rmempty = true;
		o.placeholder = 'my-nas';

		o = s.option(form.ListValue, 'proto', _('Punch Type'));
		o.value('udp', 'IPv4-UDP');
		o.value('tcp', 'IPv4-TCP');
		o.default = 'udp';
		o.rmempty = false;
		o.description = _('UDP punching is reliable. TCP punching needs cone NAT and is experimental.');

		o = s.option(form.Value, 'channel_port', _('Channel Listen Port'));
		o.datatype = 'port';
		o.default = '16666';
		o.rmempty = false;
		o.description = _('Local port used to hold the NAT mapping.');

		o = s.option(form.Flag, 'local_forward', _('Built-in Port Forwarding'));
		o.default = '1';
		o.description = _('Relay the punched channel to the LAN target below. Disable if you handle forwarding yourself.');

		o = s.option(form.Value, 'target_ip', _('LAN Target IP'));
		o.datatype = 'ip4addr';
		o.rmempty = true;
		o.placeholder = '192.168.1.100';

		o = s.option(form.Value, 'target_port', _('LAN Target Port'));
		o.datatype = 'port';
		o.rmempty = true;
		o.placeholder = '16666';

		o = s.option(form.Value, 'bind_ip', _('Bind Source IP (optional)'));
		o.datatype = 'ip4addr';
		o.rmempty = true;
		o.description = _('For multi-WAN / multi-PPPoE setups. Leave empty for normal use.');

		o = s.option(form.Value, 'bind_device', _('Bind Interface (optional)'));
		o.rmempty = true;
		o.placeholder = 'wan';
		o.description = _('Bind the channel to a specific interface. Leave empty for normal use.');

		o = s.option(form.Flag, 'check_enabled', _('Channel Liveness Check'));
		o.default = '1';
		o.description = _('Automatically re-punch the channel when the mapping is lost.');

		return m.render();
	}
});
