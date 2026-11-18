# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
from paths import ROOT  # noqa: F401
import json
import socket
import struct
import tempfile
import threading
import unittest
from unittest.mock import patch

import online


class ServerChoiceTests(unittest.TestCase):
    def test_kind_of_settings_from_before_the_choice(self):
        self.assertEqual(online.stored_kind({'online_server': online.SHADNET_SERVER}), 'public')
        self.assertEqual(online.stored_kind({'online_server': ''}), 'public')
        self.assertEqual(online.server_kind({'online_server': '100.64.0.7:31313'}), 'own')

    def test_shadps4_s_public_server_is_seamless_hunt_now(self):
        for settings in ({}, {'online_server': online.SHADNET_SERVER},
                         {'online_server_kind': 'public', 'online_server': '100.64.0.7:31313'}):
            self.assertEqual(online.server_kind(settings), 'seamlesshunt')
        self.assertEqual(online.server_kind({'online_server_kind': 'thd'}), 'thd')

    def test_one_account_for_each_kind_of_server(self):
        settings = {'online_server_kind': 'own', 'online_npid': 'me', 'online_password': 'pw',
                    'online_accounts': {'public': {'npid': 'pub', 'password': 'p2'}}}
        self.assertEqual(online.account(settings, 'public'), ('pub', 'p2'))
        # The chosen server's account from before online_accounts existed.
        self.assertEqual(online.account(settings, 'own'), ('me', 'pw'))
        old = {'online_server': online.SHADNET_SERVER, 'online_npid': 'me', 'online_password': 'pw'}
        self.assertEqual(online.account(old, 'public'), ('me', 'pw'))
        self.assertEqual(online.account(old, 'own'), ('', ''))
        # The public server's account is not Seamless Hunt's, now the game goes there.
        self.assertEqual(online.account(old, 'seamlesshunt'), ('', ''))

    def test_public_server_ignores_the_own_server_fields(self):
        server, webapi, community = online.addresses({
            'online_server_kind': 'public', 'online_server': '100.64.0.7',
            'online_webapi': 'http://100.64.0.7:9999', 'online_community': ''})
        self.assertEqual((server, webapi, community), (online.SEAMLESSHUNT_SERVER,
                                                       online.SEAMLESSHUNT_WEBAPI,
                                                       online.SEAMLESSHUNT_GAME))

    def test_own_server_gets_the_default_ports(self):
        settings = {'online_server_kind': 'own', 'online_server': '100.64.0.7'}
        self.assertEqual(online.addresses(settings)[:2],
                         ('100.64.0.7:31313', 'http://100.64.0.7:31315'))
        settings['online_webapi'] = 'http://100.64.0.7:8080'
        self.assertEqual(online.addresses(settings)[1], 'http://100.64.0.7:8080')

    def test_own_server_left_empty_is_seamless_hunt(self):
        self.assertEqual(online.addresses({'online_server_kind': 'own', 'online_server': ''})[0],
                         online.SEAMLESSHUNT_SERVER)

    def test_game_server_typed_without_scheme(self):
        self.assertEqual(online.community_address('http://example.org:20443'),
                         'http://example.org')
        self.assertEqual(online.community_address('example.org:20443'), 'https://example.org')
        # A server whose port 20443 speaks plain http, as seamlesshunt's (issue #9).
        try:
            listener = socket.create_server(('127.0.0.1', 20443))
        except OSError:
            self.skipTest('port 20443 is busy')

        def answer():
            peer, _ = listener.accept()
            peer.recv(1024)
            peer.sendall(b'HTTP/1.0 400 Bad Request\r\n\r\n')
            peer.close()
        thread = threading.Thread(target=answer)
        thread.start()
        try:
            self.assertEqual(online.community_address('127.0.0.1:20443', probe=True),
                             'http://127.0.0.1')
        finally:
            thread.join(5)
            listener.close()

    def test_seamless_hunt_bloodstains_off_unless_kept(self):
        # They crash the game with "Transaction failed" there (issue #10).
        keys = {f'http://{host}:20443/tomb_messenger/message_area'
                for host in online.SEAMLESSHUNT_HOSTS}
        with tempfile.TemporaryDirectory() as tmp, \
                patch.object(online, 'summon_service', return_value=False):
            def written(community, tombs=False):
                path = online.write_overrides(tmp, community, 'http://x:31315', tombs=tombs)
                return json.loads(path.read_text())
            off = written('http://play.seamlesshunt.com:20443')
            self.assertEqual({k: off[k] for k in keys}, dict.fromkeys(keys, online.NOWHERE))
            self.assertFalse(keys & written('http://play.seamlesshunt.com', tombs=True).keys())
            self.assertFalse(keys & written('https://thehuntersdream.com').keys())

    def test_seamless_hunt_choice_sets_its_servers(self):
        settings = {'online_server_kind': 'seamlesshunt', 'online_server': '100.64.0.7',
                    'online_community': 'thehuntersdream.com', 'online_npid': 'me'}
        self.assertEqual(online.addresses(settings),
                         ('seamlesshunt.com:31314', 'http://play.seamlesshunt.com:31315',
                          'http://play.seamlesshunt.com'))
        env = online.environment(settings)
        self.assertEqual((env['BB_SHADNET_SERVER'], env['BB_COMMUNITY_SERVER']),
                         ('seamlesshunt.com:31314', 'http://play.seamlesshunt.com'))
        self.assertEqual(env['BB_SEAMLESSHUNT_TOMBS'], '0')

    def test_seamless_hunt_goes_through_its_server_link(self):
        # Since BBSC 1.4.0: the link's UDP port, its key, and the sign-in's id and secret instead of
        # a typed name and password (issue #56).
        settings = {'online_server_kind': 'seamlesshunt', 'online_npid': 'typed',
                    'online_password': 'typed-password', 'seamlesshunt_id': 'u847cd475bed05e',
                    'seamlesshunt_secret': '6900a1b2' + 'f' * 24, 'seamlesshunt_name': 'hunter'}
        env = online.environment(settings)
        self.assertEqual((env['BB_SHADNET_LINK'], env['BB_SHADNET_SERVER_KEY']),
                         ('1', online.SEAMLESSHUNT_KEY))
        self.assertEqual((env['BB_SHADNET_NPID'], env['BB_SHADNET_PASSWORD']),
                         ('u847cd475bed05e', '6900a1b2' + 'f' * 24))
        own = online.environment({'online_server_kind': 'own', 'online_server': '100.64.0.7'})
        self.assertNotIn('BB_SHADNET_LINK', own)
        self.assertNotIn('BB_SHADNET_SERVER_KEY', own)

    def test_seamless_hunt_sign_in_holds_29_days(self):
        issued = 0x6900a1b2
        settings = {'seamlesshunt_id': 'u1', 'seamlesshunt_secret': f'{issued:08x}' + 'f' * 24}
        self.assertTrue(online.seamlesshunt_signed_in(settings, now=issued + 28 * 86400))
        self.assertFalse(online.seamlesshunt_signed_in(settings, now=issued + 29 * 86400 + 1))
        self.assertFalse(online.seamlesshunt_signed_in({}, now=issued))
        self.assertFalse(online.seamlesshunt_signed_in(
            {'seamlesshunt_id': 'u1', 'seamlesshunt_secret': 'not-hex'}, now=issued))

    def test_environment(self):
        env = online.environment({
            'online_server_kind': 'own', 'online_server': '100.64.0.7', 'online_npid': ' Hunter ',
            'online_password': 'secret', 'online_upnp': False, 'online_p2p_port': 3658,
            'online_seamless': True})
        self.assertEqual(env['BB_SHADNET_SERVER'], '100.64.0.7:31313')
        self.assertEqual(env['BB_SHADNET_NPID'], 'Hunter')
        self.assertEqual(env['BB_UPNP'], '0')
        self.assertEqual(env['BB_P2P_PORT'], '3658')
        self.assertEqual(env['SHADPS4_BLOODBORNE_SEAMLESS_COOP'], '1')

    def test_default_port_and_seamless_only_with_an_own_server(self):
        env = online.environment({'online_server_kind': 'seamlesshunt', 'online_p2p_port': 0,
                                  'online_seamless': True})
        self.assertNotIn('BB_P2P_PORT', env)  # the online module's own, 3658
        self.assertNotIn('SHADPS4_BLOODBORNE_SEAMLESS_COOP', env)

    def test_bbsc_on_unless_turned_off(self):
        self.assertEqual(online.environment({'online_server_kind': 'seamlesshunt'})['BB_BBSC'], '1')
        self.assertNotIn('BB_BBSC', online.environment({'online_server_kind': 'seamlesshunt', 'bbsc': False}))

    def test_the_hunters_dream_through_the_online_module(self):
        env = online.environment({'online_server_kind': 'thd', 'thd_online_id': 'Hunter',
                                  'thd_token': 'token', 'online_npid': 'other', 'bbsc': True})
        self.assertEqual(env, {'BB_ONLINE': '1', 'BB_NET_BACKEND': 'thd',
                               'BB_COMMUNITY_SERVER': 'https://thehuntersdream.com',
                               'BB_THD_ONLINE_ID': 'Hunter', 'BB_THD_TOKEN': 'token'})

    def test_shadps4_s_old_default_server_is_not_an_own_server(self):
        self.assertEqual(online.server_kind({'online_server': 'srv.shadps4.net:31313'}), 'seamlesshunt')


class StunTests(unittest.TestCase):
    """The connection test's UDP ping against a stand-in for shadnet-p2p's StunServer, which
    answers the 21-byte ping behind the 0xffff signaling header with the sender's address."""

    def serve(self, answer=True, public=False):
        server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        server.bind(('127.0.0.1', 0))
        self.addCleanup(server.close)
        received = []

        def run():
            # A shadp2p server answers the 4-byte vport header; the shadPS4 team's, its own (it
            # drops the other one).
            header = online.SERVER_SIGNALING_HEADER if public else b'\xff\xff\xff\xff'
            while True:
                try:
                    data, sender = server.recvfrom(64)
                except OSError:  # closed by the test's cleanup
                    return
                received.append(data)
                if data.startswith(header):
                    break
            if answer:
                server.sendto(header + socket.inet_aton(sender[0])
                              + struct.pack('!H', sender[1]), sender)
        threading.Thread(target=run, daemon=True).start()
        return server.getsockname()[1], received

    def test_public_address_from_the_answer(self):
        port, received = self.serve()
        address, public_port = online.stun_ping('127.0.0.1', port, timeout=2)
        self.assertEqual(address, '127.0.0.1')
        self.assertGreater(public_port, 0)
        ping = received[0]
        self.assertEqual(len(ping), 4 + 21)
        self.assertEqual(ping[:5], b'\xff\xff\xff\xff\x01')
        self.assertEqual(ping[5:21].rstrip(b'\0'), online.STUN_TEST_ID)

    def test_public_server_framing(self):
        port, received = self.serve(public=True)
        address, public_port = online.stun_ping('127.0.0.1', port, timeout=2)
        self.assertEqual(address, '127.0.0.1')
        self.assertGreater(public_port, 0)
        self.assertEqual(received[-1][:7], online.SERVER_SIGNALING_HEADER + b'\x01')

    def test_no_answer(self):
        port, _received = self.serve(answer=False)
        with self.assertRaises(TimeoutError):
            online.stun_ping('127.0.0.1', port, timeout=0.2, attempts=1)


class LoginTests(unittest.TestCase):
    """The connection test's sign-in against a stand-in for a shadNet server: ServerInfo with its
    protocol version, then the Login reply's error byte."""

    def serve(self, error=0, version=1, notify_first=False):
        server = socket.socket()
        server.bind(('127.0.0.1', 0))
        server.listen(1)
        self.addCleanup(server.close)
        received = []

        def send(sock, kind, command, payload):
            sock.sendall(online.SHADNET_HEADER.pack(kind, command, 15 + len(payload), 0) + payload)

        def run():
            try:
                sock, _ = server.accept()
            except OSError:  # closed by the test's cleanup without a connection
                return
            with sock:
                send(sock, 3, 0, struct.pack('<I', version))
                header = sock.recv(15)
                if len(header) < 15:  # the client gave up after ServerInfo (another version)
                    return
                kind, command, total, _id = online.SHADNET_HEADER.unpack(header)
                body = b''
                while len(body) < total - 15:
                    body += sock.recv(total - 15 - len(body))
                received.append((kind, command, body))
                if notify_first:
                    send(sock, 2, 7, b'\0\0')
                send(sock, 1, command, bytes([error]))
        threading.Thread(target=run, daemon=True).start()
        return server.getsockname()[1], received

    def test_signed_in(self):
        port, received = self.serve(error=0, notify_first=True)
        self.assertEqual(online.shadnet_login('127.0.0.1', port, 'hunter', 'secret'), (True, ''))
        kind, command, body = received[0]
        self.assertEqual((kind, command), (0, 0))
        request = body[4:]
        self.assertEqual(struct.unpack('<I', body[:4])[0], len(request))
        self.assertTrue(request.startswith(b'\x0a\x06hunter\x12\x06secret'))

    def test_wrong_password_and_already_signed_in(self):
        port, _ = self.serve(error=8)
        self.assertEqual(online.shadnet_login('127.0.0.1', port, 'hunter', 'bad'),
                         (False, 'wrong name or password'))
        port, _ = self.serve(error=6)
        self.assertEqual(online.shadnet_login('127.0.0.1', port, 'hunter', 'secret'),
                         (False, 'already signed in'))

    def test_another_protocol(self):
        port, _ = self.serve(version=2)
        self.assertEqual(online.shadnet_login('127.0.0.1', port, 'hunter', 'secret'),
                         (False, 'protocol v2'))


    def test_register(self):
        port, received = self.serve(error=0)
        self.assertEqual(online.shadnet_register('127.0.0.1', port, 'hunter', 'secret'), (True, ''))
        kind, command, body = received[0]
        self.assertEqual((kind, command), (0, 2))
        # No email given: one made from the name, as Seamless Hunt's account tool does.
        self.assertEqual(body[4:], b'\x0a\x06hunter\x12\x06secret\x22\x11hunter@bbsc.local')
        port, received = self.serve(error=11)
        self.assertEqual(online.shadnet_register('127.0.0.1', port, 'hunter', 'secret',
                                                 'me@example.org', 'k'),
                         (False, 'the name is taken'))
        self.assertTrue(received[0][2].endswith(b'\x22\x0eme@example.org\x2a\x01k'))

if __name__ == '__main__':
    unittest.main()
