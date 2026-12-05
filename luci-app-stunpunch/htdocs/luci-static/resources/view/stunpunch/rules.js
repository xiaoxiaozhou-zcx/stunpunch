'use strict';
'require view';
'require form';

return view.extend({
	render: function() {
		var m, s, o;

		m = new form.Map('stunpunch',
			_('STUN Punch - Rules'),
			_('Each rule keeps one NAT mapping alive through STUN and relays the discovered public port to a LAN service. ' +
			  'Pick a channel port that is not used by anything else, preferably above 10240.'));

		s = m.section(form.TypedSection, 'rule', _('Rules'));
		s.anonymous = true;
		s.addremove = true;
		s.sortable = true;

		o = s.option(form.Flag, 'enabled', _('Enabled'));
		o.default = '1';
		o.rmempty = false;

		o = s.option(form.Value, 'name', _('Rule Name'));
		o.rmempty = true;
		o.placeholder = 'nas';

		o = s.option(form.ListValue, 'proto', _('Protocol'));
		o.value('udp', 'UDP');
		o.value('tcp', 'TCP');
		o.default = 'udp';
		o.rmempty = false;
		o.description = _('UDP works behind any cone NAT. TCP punching is experimental and needs a cone NAT that keeps the mapping for outbound connections.');

		o = s.option(form.Value, 'listen_port', _('Channel Port'));
		o.datatype = 'port';
		o.placeholder = '20000';
		o.rmempty = false;
		o.description = _('Local port used to hold the mapping; inbound traffic is accepted on this port.');

		o = s.option(form.Flag, 'forward', _('Built-in Relay'));
		o.default = '1';
		o.description = _('Relay the channel to the LAN target below. Disable to only expose the mapping.');

		o = s.option(form.Value, 'target_host', _('LAN Target Address'));
		o.rmempty = true;
		o.placeholder = '192.168.1.100';
		o.description = _('IPv4 address or host name of the service to expose.');

		o = s.option(form.Value, 'target_port', _('LAN Target Port'));
		o.datatype = 'port';
		o.rmempty = true;
		o.placeholder = '80';

		o = s.option(form.Value, 'bind_ip', _('Bind Source IP (optional)'));
		o.datatype = 'ip4addr';
		o.rmempty = true;
		o.description = _('For multi-WAN setups: send the STUN traffic from this source address.');

		o = s.option(form.Value, 'bind_device', _('Bind Interface (optional)'));
		o.rmempty = true;
		o.placeholder = 'wan';
		o.description = _('Bind the channel to a specific interface, e.g. a second PPPoE link.');

		return m.render();
	}
});
