#!/usr/bin/env python3
"""Tiny mock UPnP IGD used by tests/test_upnp.sh (no external dependencies)."""
import argparse
import http.server
import socket
import struct
import threading
import time
import urllib.parse

DESC = """<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0">
 <device>
  <deviceType>urn:schemas-upnp-org:device:InternetGatewayDevice:1</deviceType>
  <friendlyName>stunpunch mock IGD</friendlyName>
  <deviceList><device>
   <deviceType>urn:schemas-upnp-org:device:WANDevice:1</deviceType>
   <deviceList><device>
    <deviceType>urn:schemas-upnp-org:device:WANConnectionDevice:1</deviceType>
    <serviceList><service>
     <serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>
     <serviceId>urn:upnp-org:serviceId:WANIPConn1</serviceId>
     <controlURL>/ctl/IPConn</controlURL>
     <eventSubURL>/evt/IPConn</eventSubURL>
     <SCPDURL>/WANIPConn1.xml</SCPDURL>
    </service></serviceList>
   </device></deviceList>
  </device></deviceList>
 </device>
</root>
"""


class State:
    actions = []


class Handler(http.server.BaseHTTPRequestHandler):
    server_version = "MockIGD/1.0"

    def log_message(self, *args):
        pass

    def _send(self, body, status=200):
        data = body.encode()
        self.send_response(status)
        self.send_header("Content-Type", 'text/xml; charset="utf-8"')
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if urllib.parse.urlparse(self.path).path == "/desc.xml":
            self._send(DESC)
        else:
            self._send("not found", 404)

    def do_POST(self):
        if urllib.parse.urlparse(self.path).path != "/ctl/IPConn":
            self._send("not found", 404)
            return
        body = self.rfile.read(int(self.headers.get("Content-Length", "0"))).decode()
        action = self.headers.get("SOAPAction", "")
        State.actions.append(action)
        if "GetExternalIPAddress" in action:
            self._send("""<?xml version="1.0"?>
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/">
<s:Body><u:GetExternalIPAddressResponse xmlns:u="urn:schemas-upnp-org:service:WANIPConnection:1">
<NewExternalIPAddress>203.0.113.7</NewExternalIPAddress>
</u:GetExternalIPAddressResponse></s:Body></s:Envelope>""")
        elif "AddPortMapping" in action:
            self._send("""<?xml version="1.0"?>
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/">
<s:Body><u:AddPortMappingResponse xmlns:u="urn:schemas-upnp-org:service:WANIPConnection:1"/>
</s:Body></s:Envelope>""")
        elif "DeletePortMapping" in action:
            self._send("""<?xml version="1.0"?>
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/">
<s:Body><u:DeletePortMappingResponse xmlns:u="urn:schemas-upnp-org:service:WANIPConnection:1"/>
</s:Body></s:Envelope>""")
        else:
            self._send("""<?xml version="1.0"?>
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/">
<s:Body><s:Fault><faultcode>s:Client</faultcode><detail>
<UPnPError xmlns="urn:schemas-upnp-org:control-1-0"><errorCode>401</errorCode>
<errorDescription>Invalid Action</errorDescription></UPnPError>
</detail></s:Fault></s:Body></s:Envelope>""", 500)


def ssdp_server(http_port, actions_file):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                        struct.pack("4s4s", socket.inet_aton("239.255.255.250"),
                                    socket.inet_aton("0.0.0.0")))
    except OSError:
        pass
    sock.bind(("", 1900))
    sock.settimeout(1)
    location = "http://127.0.0.1:%d/desc.xml" % http_port
    reply = (
        "HTTP/1.1 200 OK\r\n"
        "CACHE-CONTROL: max-age=120\r\n"
        "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
        "USN: uuid:stunpunch-mock::urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
        "LOCATION: %s\r\n"
        "SERVER: MockIGD/1.0 UPnP/1.1\r\n"
        "\r\n" % location
    ).encode()
    while True:
        try:
            data, addr = sock.recvfrom(2048)
        except socket.timeout:
            continue
        if b"M-SEARCH" not in data:
            continue
        sock.sendto(reply, addr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--http-port", type=int, default=54321)
    ap.add_argument("--actions", default="/tmp/mock-upnp-actions.log")
    args = ap.parse_args()
    httpd = http.server.HTTPServer(("127.0.0.1", args.http_port), Handler)
    threading.Thread(target=ssdp_server, args=(args.http_port, args.actions),
                     daemon=True).start()
    with open(args.actions, "w") as f:
        f.write("")
    httpd.serve_forever()


if __name__ == "__main__":
    main()
