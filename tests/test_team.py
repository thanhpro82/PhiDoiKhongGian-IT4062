#!/usr/bin/env python3
"""
Automated end-to-end test suite for Team module (Issues #5 & #6).
Tests all 9 commands:
  TEAM_CREATE, TEAM_LIST, TEAM_INFO, TEAM_LEAVE,
  TEAM_INVITE, TEAM_ACCEPT_INVITE, TEAM_REQUEST, TEAM_APPROVE, TEAM_KICK
including push notifications (210) and edge cases.
"""

import re
import time

from harness import (ROOT, TestClient, account, all_at_once, expect, form_squads, game_server, notes_with, run_parts,
                     sign_in, workspace)


PILOTS = [f"pilot{i}" for i in range(1, 5)]


def assert_code(resp: str, expected_code: str, ctx: str):
    assert resp.startswith(expected_code + " "), f"{ctx}: expected {expected_code}, got {resp!r}"


def run_tests():
    with workspace("".join(account(name, coins=1000) for name in PILOTS)) as workdir:
        with game_server(workdir) as port:
            scenario(port)


def scenario(port):
    clients = []
    try:
        c1 = TestClient("pilot1", port)
        c2 = TestClient("pilot2", port)
        c3 = TestClient("pilot3", port)
        c4 = TestClient("pilot4", port)
        clients = [c1, c2, c3, c4]

        # 1. Unauthenticated checks (401)
        for unauth_cmd in [
            "TEAM_CREATE Alpha",
            "TEAM_LIST",
            "TEAM_INFO",
            "TEAM_INVITE pilot2",
            "TEAM_ACCEPT_INVITE Alpha",
            "TEAM_REQUEST Alpha",
            "TEAM_APPROVE pilot2",
            "TEAM_KICK pilot2",
            "TEAM_LEAVE",
        ]:
            assert_code(c1.cmd(unauth_cmd), "401", f"Unauth {unauth_cmd}")
        print("[PASS] 1. Unauthenticated 401 checks")

        # Login 4 pilots
        all_at_once(clients, "LOGIN {} pw", 200)

        # 2. Empty TEAM_LIST & TEAM_INFO / TEAM_LEAVE without team
        resp = c1.cmd("TEAM_LIST")
        assert_code(resp, "200", "Empty TEAM_LIST")
        assert "chua co doi" in resp, resp
        assert_code(c1.cmd("TEAM_INFO"), "404", "TEAM_INFO without team")
        assert_code(c1.cmd("TEAM_LEAVE"), "404", "TEAM_LEAVE without team")
        print("[PASS] 2. Empty TEAM_LIST & no-team 404 checks")

        # 3. TEAM_CREATE validation & lifecycle
        assert_code(c1.cmd("TEAM_CREATE"), "400", "TEAM_CREATE missing arg")
        assert_code(c1.cmd("TEAM_CREATE " + "A" * 32), "400", "TEAM_CREATE too long")
        long_name = c1.cmd("TEAM_CREATE " + "\u1ebf" * 11)      # 11 letters, but 33 bytes
        assert_code(long_name, "400", "TEAM_CREATE too long with accents")
        assert "toi da 31 byte" in long_name, long_name
        assert_code(c1.cmd("TEAM_CREATE Alpha"), "201", "TEAM_CREATE Alpha")
        assert_code(c1.cmd("TEAM_CREATE Beta"), "409", "TEAM_CREATE while already in team")
        assert_code(c2.cmd("TEAM_CREATE Alpha"), "409", "TEAM_CREATE duplicate name")

        lst = c1.cmd("TEAM_LIST")
        assert_code(lst, "200", "TEAM_LIST with Alpha")
        assert "Alpha (Leader: pilot1, 1/3, DANG RANH)" in lst, lst

        info = c1.cmd("TEAM_INFO")
        assert_code(info, "200", "TEAM_INFO Alpha")
        assert "Doi: Alpha" in info and "Doi truong: pilot1" in info and "Thanh vien (1/3): pilot1" in info, info
        print("[PASS] 3. TEAM_CREATE, TEAM_LIST, TEAM_INFO checks")

        # 4. TEAM_INVITE & TEAM_ACCEPT_INVITE + 210 push notifications
        assert_code(c1.cmd("TEAM_INVITE"), "400", "TEAM_INVITE missing arg")
        assert_code(c1.cmd("TEAM_INVITE pilot1"), "400", "TEAM_INVITE self")
        assert_code(c1.cmd("TEAM_INVITE nobody999"), "404", "TEAM_INVITE nonexistent")
        assert_code(c1.cmd("TEAM_INVITE pilot2"), "200", "TEAM_INVITE pilot2")
        assert_code(c1.cmd("TEAM_INVITE pilot2"), "409", "TEAM_INVITE duplicate")

        notes_with(c2, "Alpha", "pilot1")

        assert_code(c3.cmd("TEAM_ACCEPT_INVITE Alpha"), "404", "Accept without invite")
        assert_code(c2.cmd("TEAM_REQUEST Alpha"), "200", "p2 also requests Alpha to test cleanup")
        notes_with(c1, "pilot2", "xin gia nhap")

        assert_code(c2.cmd("TEAM_ACCEPT_INVITE Alpha"), "200", "p2 accepts invite")
        notes_with(c1, "pilot2", "Alpha", "da chap nhan loi moi")

        info = c1.cmd("TEAM_INFO")
        assert "Thanh vien (2/3): pilot1, pilot2" in info, info
        assert "Loi moi da gui: Khong co" in info, info
        assert "Xin gia nhap: Khong co" in info, info
        print("[PASS] 4. TEAM_INVITE, TEAM_ACCEPT_INVITE & 210 push checks")

        # 5. Non-leader permission checks (403)
        assert_code(c2.cmd("TEAM_INVITE pilot3"), "403", "Non-leader TEAM_INVITE")
        assert_code(c2.cmd("TEAM_APPROVE pilot3"), "403", "Non-leader TEAM_APPROVE")
        assert_code(c2.cmd("TEAM_KICK pilot1"), "403", "Non-leader TEAM_KICK")
        print("[PASS] 5. Non-leader 403 permission checks")

        # 6. TEAM_REQUEST & TEAM_APPROVE + 3-member cap
        assert_code(c3.cmd("TEAM_REQUEST NoSuchTeam"), "404", "Request nonexistent team")
        assert_code(c3.cmd("TEAM_REQUEST Alpha"), "200", "p3 requests Alpha")
        assert_code(c3.cmd("TEAM_REQUEST Alpha"), "409", "p3 duplicate request")

        notes_with(c1, "pilot3", "TEAM_APPROVE pilot3")

        assert_code(c1.cmd("TEAM_APPROVE pilot4"), "404", "Approve non-requested user")
        assert_code(c1.cmd("TEAM_APPROVE pilot3"), "200", "Approve pilot3")

        notes_with(c3, "Alpha")
        notes_with(c2, "pilot3")

        # Team full (3/3)
        assert_code(c1.cmd("TEAM_INVITE pilot4"), "409", "Invite when team full")
        assert_code(c4.cmd("TEAM_REQUEST Alpha"), "409", "Request when team full")
        print("[PASS] 6. TEAM_REQUEST, TEAM_APPROVE & 3/3 full cap checks")

        # 7. TEAM_KICK & edge cases
        assert_code(c1.cmd("TEAM_KICK pilot1"), "400", "Leader self-kick")
        assert_code(c1.cmd("TEAM_KICK pilot4"), "404", "Kick non-member")
        assert_code(c1.cmd("TEAM_KICK pilot3"), "200", "Kick pilot3")

        notes_with(c3, "xoa khoi doi")
        notes_with(c2, "pilot3")
        assert_code(c3.cmd("TEAM_INFO"), "404", "Kicked user TEAM_INFO -> 404")
        print("[PASS] 7. TEAM_KICK & 210 notification checks")

        # 8. Cross-team pending invite/request cleanup on join
        assert_code(c3.cmd("TEAM_CREATE Beta"), "201", "p3 creates Beta")
        assert_code(c1.cmd("TEAM_INVITE pilot4"), "200", "Alpha invites p4")
        assert_code(c3.cmd("TEAM_INVITE pilot4"), "200", "Beta invites p4")
        assert_code(c4.cmd("TEAM_REQUEST Beta"), "200", "p4 requests Beta")
        c4.drain_notifications()
        c3.drain_notifications()

        assert_code(c4.cmd("TEAM_ACCEPT_INVITE Alpha"), "200", "p4 joins Alpha")
        c1.drain_notifications()
        c2.drain_notifications()

        beta_info = c3.cmd("TEAM_INFO")
        assert "Loi moi da gui: Khong co" in beta_info, beta_info
        assert "Xin gia nhap: Khong co" in beta_info, beta_info
        print("[PASS] 8. Cross-team pending invite/request cleanup checks")

        # 9. TEAM_LEAVE: normal member, leader transfer, and disband
        assert_code(c4.cmd("TEAM_LEAVE"), "200", "p4 leaves Alpha")
        notes_with(c1, "pilot4")
        notes_with(c2, "pilot4")

        resp = c1.cmd("TEAM_LEAVE")
        assert_code(resp, "200", "Leader p1 leaves Alpha")
        assert "pilot2" in resp, resp
        notes_with(c2, "pilot2", "Doi truong moi")

        # Verify pilot2 is now leader and can invite
        assert_code(c2.cmd("TEAM_INVITE pilot4"), "200", "New leader p2 invites p4")
        c4.drain_notifications()

        # Last member leaves -> disband
        resp = c2.cmd("TEAM_LEAVE")
        assert_code(resp, "200", "Last member p2 leaves Alpha")
        assert "giai tan" in resp, resp

        lst = c3.cmd("TEAM_LIST")
        assert "Alpha" not in lst and "Beta" in lst, lst

        resp = c3.cmd("TEAM_LEAVE")
        assert_code(resp, "200", "Last member p3 leaves Beta")
        assert "giai tan" in resp, resp

        lst = c1.cmd("TEAM_LIST")
        assert "chua co doi" in lst, lst
        print("[PASS] 9. TEAM_LEAVE (member leave, leader transfer, disband) checks")

    finally:
        for c in clients:
            c.close()


def flood():
    """Whoever sends invitations without end cannot bury another pilot: only so many per account go out."""
    header = (ROOT / "common/protocol.h").read_text(encoding="utf-8")
    burst, every = (int(re.search(rf"#define {name}\s+(\d+)", header)[1]) for name in ("CONTACT_BURST", "CONTACT_EVERY_MS"))
    with workspace("".join(map(account, PILOTS))) as workdir, game_server(workdir) as port:
        inviter, victim, guest, leader = sign_in(port, *PILOTS)
        expect(leader, "TEAM_CREATE Beta", 201)

        def invite():
            expect(inviter, "TEAM_CREATE Alpha", 201)
            reply = inviter.cmd("TEAM_INVITE pilot2")
            expect(inviter, "TEAM_LEAVE", 200)
            return reply

        def request():
            reply = guest.cmd("TEAM_REQUEST Beta")
            if reply.startswith("200"):
                expect(leader, "TEAM_APPROVE pilot3", 200)
                expect(leader, "TEAM_KICK pilot3", 200)
            return reply

        def challenge():
            expect(victim, "TEAM_CREATE Gamma", 201)        # a new squad every time: the old one would have to wait
            reply = victim.cmd("CHALLENGE_SEND Beta")
            expect(victim, "TEAM_LEAVE", 200)
            return reply

        for act in (invite, request, challenge):
            started = time.monotonic()
            replies = [act() for _ in range(3 * burst)]
            passed = sum(reply.startswith("200") for reply in replies)
            allowed = burst + (time.monotonic() - started) * 1000 / every + 1
            assert all(reply.startswith("200") for reply in replies[:burst]) and passed <= allowed, (passed, allowed)
            assert all(reply.startswith(("200 ", "429 Ban dang gui qua nhieu")) for reply in replies), replies
            if act is invite:
                assert len([note for note in victim.drain_notifications() if "moi ban gia nhap doi" in note]) == passed
            time.sleep(1.2 * every / 1000)
            assert act().startswith("200"), "waiting must help"
        time.sleep(burst * every / 1000)
        expect(victim, "TEAM_CREATE Gamma", 201)
        replies = [victim.cmd(f"TEAM_READY {i % 2}") for i in range(1, 6 * burst)]
        assert all(reply.startswith("200") for reply in replies[:2 * burst]) and replies[-2][:3] == "429", replies
        print(f"[PASS] 10. {burst} invitations, requests, challenges or changes of mind in a row, then one every {every} ms")


def offers():
    """Nobody can stand between two squads that want to play, and whoever waits for an answer learns that none will come."""
    names = ("ann", "bob", "eve", "kim", "sam")
    with workspace("".join(map(account, names))) as workdir, game_server(workdir) as port:
        ann, bob, eve, kim, sam = players = sign_in(port, *names)
        form_squads(("Red", [ann]), ("Blue", [bob]), ("Eve", [eve]))
        for squad in ("Red", "Blue"):
            expect(eve, f"CHALLENGE_SEND {squad}", 200)
        expect(bob, "CHALLENGE_DECLINE Eve", 200)
        expect(eve, "CHALLENGE_SEND Blue", 409, "vua tu choi")
        expect(ann, "CHALLENGE_SEND Blue", 200)
        rows = expect(ann, "TEAM_LIST UI", 200).split()[2:]
        assert [rows[i + 6] for i in range(0, len(rows), 7) if rows[i] == "Blue"] == ["1"], rows
        for player in (ann, bob):
            expect(player, "TEAM_READY 1", 200)
        for player in players:
            player.drain_notifications()
        expect(bob, "CHALLENGE_ACCEPT Red", 200)
        notes_with(eve, "CHALLENGE | Loi thach dau cua doi 'Eve' gui doi 'Red' da bi huy: doi 'Red' da vao tran.")
        expect(ann, "BATTLE_SURRENDER", 200)
        expect(eve, "CHALLENGE_SEND Blue", 200)             # a refusal is forgotten after a battle
        print("[PASS] 11. Challenges wait side by side: a stranger cannot keep two squads apart")

        def told(player, *lines):
            notes = [line for line in player.drain_notifications(wait=0.15) if "gia nhap" in line or "CHALLENGE" in line]
            assert notes == [f"210 {line}" for line in lines], (player.name, notes)

        expect(eve, "TEAM_INVITE kim", 200)
        expect(sam, "TEAM_REQUEST Eve", 200)
        for player in players:
            player.drain_notifications(wait=0.05)
        expect(eve, "TEAM_LEAVE", 200)
        told(kim, "Loi moi 'kim' gia nhap doi 'Eve' da bi huy: doi da giai tan.")
        told(sam, "Don cua 'sam' xin gia nhap doi 'Eve' da bi huy: doi da giai tan.")
        told(bob, "CHALLENGE | Loi thach dau cua doi 'Eve' gui doi 'Blue' da bi huy: doi 'Eve' da giai tan.")
        told(eve)
        expect(ann, "TEAM_INVITE kim", 200)
        for squad in ("Red", "Blue"):
            expect(kim, f"TEAM_REQUEST {squad}", 200)
        for player in players:
            player.drain_notifications(wait=0.05)
        expect(kim, "TEAM_ACCEPT_INVITE Red", 200)
        told(ann, "Nguoi choi 'kim' da chap nhan loi moi va gia nhap doi 'Red' (2/3).")
        told(bob, "Don cua 'kim' xin gia nhap doi 'Blue' da bi huy: phi cong da vao doi khac.")
        told(kim)
        for player in (ann, bob):
            expect(player, "TEAM_INFO", 200, "Loi moi da gui: Khong co | Xin gia nhap: Khong co")
        print("[PASS] 12. Invitations, requests and challenges that are void are taken back with a word to those who wait")

        # A name is shown on the terminals of others
        for name in (b"\x9b2J", b"\xc2\x9b2J", b"\xd0", b"\xe1\xbb", b"caf\xe9", b"\xc0\xaf", b"\xff"):
            sam.sock.sendall(b"TEAM_CREATE " + name + b"\n")
            assert sam.recv_line().startswith("400 "), name
        for name in ("Đội_Sao", "\u00a0", "艦隊", "🚀"):
            expect(sam, f"TEAM_CREATE {name}", 201)
            expect(sam, "TEAM_LEAVE", 200)
        print("[PASS] 13. A squad name is correct UTF-8 without control characters")


if __name__ == "__main__":
    run_parts(__file__, {"team": run_tests, "flood": flood, "offers": offers}, "ALL TEAM END-TO-END TESTS PASSED!")
