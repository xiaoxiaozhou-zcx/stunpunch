'use strict';
'require view';
'require form';
'require network';
'require uci';

return view.extend({
	load: function() {
		return Promise.all([
			network.getDevices(),
			network.getNetworks(),
			uci.load('stunpunch')
		]);
	},

	render: function(data) {
		var m, s, o;
		var devices = data[0] || [];
		var networks = data[1] || [];
		var names = {};

		function remember(name, label) {
			if (!name)
				return;
			if (!names[name])
				names[name] = [];
			if (label && names[name].indexOf(label) < 0)
				names[name].push(label);
		}

		devices.forEach(function(dev) {
			remember(dev.getName(), null);
		});

		networks.forEach(function(net) {
			var dev = null, devname = null;
			try {
				dev = net.getL3Device();
			} catch (e) {}
			if (dev)
				devname = dev.getName();
			if (!devname) {
				try {
					devname = net.getIfname();
				} catch (e) {}
			}
			remember(devname, net.getName());
		});

		/* Keep values already stored in the configuration visible even when
		 * the interface is currently down or has been renamed. */
		uci.sections('stunpunch', 'rule', function(section) {
			remember(section.bind_device, null);
		});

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

		o = s.option(form.ListValue, 'bind_device', _('Bind Interface (optional)'));
		o.rmempty = true;
		o.value('', _('Auto (default route)'));
		Object.keys(names).sort().forEach(function(name) {
			var aliases = names[name];
			var label = aliases.length
				? aliases.join('/').toUpperCase() + ' (' + name + ')'
				: name;
			o.value(name, label);
		});
		o.description = _('Leave empty to use the default route. The list contains the Linux network interfaces; for PPPoE choose the pppoe-wan device. This is needed for multi-WAN setups to send STUN traffic out the right line.');

		o = s.option(form.Flag, 'upnp', _('Ask Upstream UPnP for a Mapping'));
		o.default = '0';
		o.rmempty = false;
		o.description = _('Use the UPnP IGD (usually the upstream optical modem or router) to open the external port. Select the interface that reaches it above. This only works when UPnP is enabled on the upstream device; it does not require STUN and is the practical option for TCP behind a second NAT.');

		o = s.option(form.Value, 'upnp_ext_port', _('External Port (optional)'));
		o.datatype = 'port';
		o.rmempty = true;
		o.placeholder = 'same as channel port';
		o.depends('upnp', '1');
		o.description = _('External port requested from the upstream IGD. Leave empty to use the channel port.');

		return m.render();
	}
});
