import dev.byteling.app.nativecore.Core;
import java.nio.file.*;
public class T {
  static int fails = 0;
  static void check(boolean c, String m) { if (!c) { fails++; System.out.println("FAIL " + m); } else System.out.println("ok   " + m); }
  static long ms = 1000;
  static int fr(boolean press, boolean dbl, boolean l, boolean r, long now) { ms += 33; return Core.frame(null, press, dbl, false, 0, l, r, 0, ms, now, -28800); }
  public static void main(String[] a) throws Exception {
    System.load(a[0]);
    String dir = a[1];
    long now = 1796018580L;
    Core.init(dir, now, -28800);
    String st = Core.command("state");
    check(st.contains("\"species\":\"egg\""), "fresh install starts with an egg");
    for (int i = 0; i < 10; i++) fr(false, false, false, false, now);
    Core.save();
    check(Files.size(Paths.get(dir, "pet.bin")) == 280 && Files.exists(Paths.get(dir, "settings.bin")), "pet.bin (280 bytes) and settings.bin saved");
    // 11 minutes later the egg hatches
    int f = fr(false, false, false, false, now + 11 * 60);
    // the lights were on (a new egg's default), so it's Grit, whatever the hour (21:56 local here)
    check(Core.command("state").contains("\"species\":\"grit\""), "egg hatched after 10 game minutes, into Grit with the lights on");
    String roster = Core.command("species");
    check(roster.contains("\"sheet\":\"seraphex\",\"name\":\"SERAPHEX\",\"stage\":\"PERFECT\"") && roster.contains("15+ battles"),
          "species roster over JNI (" + roster.length() + " chars)");
    // the game asks for a duel through the event queue: open LINK with a peer, pick it, BATTLE
    Core.setPeers("1 6 3 2 120 -1 BOARDPET\n123456 7 2 1 90 3 PHONEPAL\nbad line", true);
    for (int i = 0; i < 200; i++) fr(false, false, false, false, now + 11 * 60);   // let the hatch animation finish
    // the tall touch layout: a tap on the top bar's first slot opens FEED, with a sound
    check(Core.height() == 263, "frame is 320x263 (the AMOLED-1.8 layout): " + Core.height());
    Core.audio();
    Core.touch(true, 20, 6); fr(false, false, false, false, now + 660);
    Core.touch(false, 20, 6); int tf = fr(false, false, false, false, now + 660);
    int[] au = Core.audio();
    check((tf & 2) != 0, "a tap on FEED opens the menu");
    check(au.length > 2 && au[0] == 1, "the tap made a sound at the default volume: " + java.util.Arrays.toString(au));
    Core.command("set music 1");
    fr(false, false, false, false, now + 660);
    au = Core.audio();
    check(au[1] != 0, "music on: the core asks for a track: " + au[1]);
    Core.command("set music 0");
    fr(false, false, false, false, now + 660);
    check(Core.audio()[1] == 0, "music off: no track");
    for (int i = 0; i < 4; i++) fr(false, true, false, false, now + 660);
    for (int i = 0; i < 100; i++) fr(false, false, false, false, now + 660);
    Core.audio();
    fr(false, true, false, false, now + 660); fr(true, false, false, false, now + 660);  // show cursor (slot 0)
    for (int i = 0; i < 4; i++) fr(false, false, false, true, now + 660);              // to LINK (slot 4)
    fr(true, false, false, false, now + 660);
    String ev = Core.pollEvents();
    check(ev != null && ev.contains("scan 1"), "LINK screen asks for a scan: " + (ev == null ? "null" : ev.trim()));
    fr(true, false, false, false, now + 660);   // pick the peer -> peer menu
    fr(true, false, false, false, now + 660);   // BATTLE (a Mote can't battle: explains instead)
    ev = Core.pollEvents();
    check(ev == null || !ev.contains("duel"), "a baby can't challenge (no duel event)");
    check(!Core.cantBattleReason().isEmpty() && Core.fighter().isEmpty(), "reason given: " + Core.cantBattleReason());
    // transfer a battle-ready pet in from "the board" through the API, the way the app does it
    String got = Core.command("petget");
    String b64 = got.replaceAll(".*\"b64\":\"([^\"]+)\".*", "$1");
    byte[] raw = java.util.Base64.getDecoder().decode(b64);
    raw[8] = 6;  // species = HEXMOTH (offset 8 in Pet), an adult
    raw[32] = 3; // energy (offset 32), so it can battle
    java.util.zip.CRC32 crc = new java.util.zip.CRC32(); crc.update(raw);
    for (int off = 0; off < raw.length; off += 90) {
      byte[] ch = java.util.Arrays.copyOfRange(raw, off, Math.min(raw.length, off + 90));
      String r = Core.command("petput " + off + " " + java.util.Base64.getEncoder().encodeToString(ch));
      if (!r.contains("\"ok\":true")) check(false, "petput " + r);
    }
    String r = Core.command("petcommit " + crc.getValue());
    check(r.contains("\"ok\":true") && Core.command("state").contains("\"species\":\"hexmoth\""), "pet replaced via petput/petcommit: " + r);
    for (int i = 0; i < 5; i++) fr(false, false, false, false, now + 700);
    // walking: no step counter, no energy; with one, 1000 steps give a point (up to full)
    check(Core.addSteps(5000, now + 700) == 0, "no step counter: walking gives nothing");
    Core.setStepsAvailable(true);
    check(Core.addSteps(600, now + 700) == 0 && Core.command("state").contains("\"steps\":{\"on\":1,\"earned\":0,\"cap\":2,\"count\":600"),
          "steps add up: " + Core.command("state").replaceAll(".*(\"steps\":\\{[^}]*\\}).*", "$1"));
    check(Core.addSteps(900, now + 700) == 1 && Core.command("state").contains("\"energy\":4"), "1000 steps: one energy point (now full)");
    check(Core.command("settings").contains("\"steps\":1,\"canSteps\":1"), "settings say walking is on");
    // energy treats: one arrives from the board, then used from the API
    Core.giftReceived("BOARDPET", 2);
    check(Core.command("state").contains("\"energyTreats\":1"), "energy treat received over JNI");
    Core.pollEvents();
    boolean sent = Core.giftOut(1, 2);
    String gev = Core.pollEvents();
    check(!sent || (gev != null && gev.contains("gift 1 energy")), "giftOut sends a gift event: " + gev);
    check(!Core.giftOut(1, 2), "a second gift within 20 minutes is refused");
    check(Core.speciesSheet(6).equals("hexmoth"), "species sheet lookup");
    int[] px = Core.sheetFrame("hexmoth", 0);
    check(px != null && px[0] == 60 && px[1] == 60 && px.length == 2 + 60 * 60, "sprite frame for the hub (60x60 ARGB, the HD set)");
    {  // the packed built-in gives back the source art pixel for pixel
      java.awt.image.BufferedImage im = javax.imageio.ImageIO.read(new java.io.File("../../../sprites/hd/hexmoth.png"));
      int bad = 0, drawn = 0;
      for (int y = 0; y < 60; y++)
        for (int x = 0; x < 60; x++) {
          int p = im.getRGB(x, y), want = 0;
          if ((p >>> 24) >= 128) {
            int c = ((p >> 19) & 31) << 11 | ((p >> 10) & 63) << 5 | ((p >> 3) & 31);
            if (c == 0xF81F) c = 0xF81E;
            want = 0xFF000000 | ((c >> 11) * 255 / 31) << 16 | (((c >> 5) & 63) * 255 / 63) << 8 | ((c & 31) * 255 / 31);
            drawn++;
          }
          if (px[2 + y * 60 + x] != want) bad++;
        }
      check(bad == 0 && drawn > 500, "hub frame matches sprites/hd/hexmoth.png (" + drawn + " drawn pixels, " + bad + " differ)");
    }
    int[] bi = Core.builtinInfo("bg_night");
    check(bi != null && bi[0] == 160 && bi[1] == 58 && bi[2] == 1, "scene sheet is 160x58, one frame");
    int[] info = Core.builtinInfo("items");
    check(info != null && info[2] == 22, "items sheet has 22 frames (with the energy jar)");
    check(Core.checkSprite("mote", new byte[]{1,2,3}).length() > 0, "garbage sprite rejected: " + Core.checkSprite("mote", new byte[]{1,2,3}));
    byte[] spr = Files.readAllBytes(Paths.get(a[2]));
    check(Core.checkSprite("mote", spr).isEmpty(), "a real .spr for mote accepted");
    check(!Core.checkSprite("icons", spr).isEmpty(), "a creature .spr refused for icons: " + Core.checkSprite("icons", spr));
    // gift from the in-game LINK menu goes out as a line for the board
    r = Core.command("act meat");
    check(r.contains("ok"), "act meat via the API: " + r);
    // LINK with a phone nearby: our challenge goes out with its uid; theirs comes back as an answer
    long t = now + 700;
    for (int i = 0; i < 4; i++) fr(false, true, false, false, t);
    for (int i = 0; i < 100; i++) fr(false, false, false, false, t);
    check(Core.linkCard().matches("\\d+ \\d+ \\d+ \\d+ \\d+ .+") || !Core.command("state").contains("\"alive\":1"),
          "link card: " + Core.linkCard());
    Core.pollEvents();
    fr(false, true, false, false, t); fr(true, false, false, false, t);
    for (int i = 0; i < 4; i++) fr(false, false, false, true, t);
    fr(true, false, false, false, t);                  // LINK
    for (int i = 0; i < 10; i++) fr(false, false, false, false, t);
    fr(false, false, false, true, t);                  // cursor to the phone (second peer)
    fr(true, false, false, false, t);                  // its menu
    boolean canFight = !Core.fighter().isEmpty();
    fr(true, false, false, false, t);                  // BATTLE
    ev = Core.pollEvents();
    if (canFight) check(ev != null && ev.contains("challenge 123456 "), "challenge to the phone by uid: " + ev);
    else check(ev == null || !ev.contains("challenge"), "can't fight now (" + Core.cantBattleReason() + "): no challenge");
    for (int i = 0; i < 4; i++) fr(false, true, false, false, t);
    for (int i = 0; i < 100; i++) fr(false, false, false, false, t);
    Core.pollEvents();
    Core.linkChallenged(777, 7, 2, 1, 90, 3, "PAL", 999);
    fr(false, false, false, false, t);
    fr(true, false, false, false, t);                  // answer the prompt
    ev = Core.pollEvents();
    check(ev != null && ev.matches("(?s).*answer [01] 777 999.*"), "answer to a phone's challenge: " + ev);
    if (canFight) check((fr(false, false, false, false, t) & 2) != 0, "accepting starts the battle");
    String before = Core.command("state").replaceAll(".*\"pills\":(\\d+).*", "$1");
    Core.giftReceived("PAL", 1);
    String after = Core.command("state").replaceAll(".*\"pills\":(\\d+).*", "$1");
    check(Integer.parseInt(after) == Integer.parseInt(before) + 1, "gift from a phone: pills " + before + " -> " + after);
    // background worker path: a day later, ticked without a UI frame
    int bg = Core.backgroundTick(dir, now + 86400, -28800);
    String st2 = Core.command("state");
    check((bg & 4) != 0 || st2.contains("\"alive\":0"), "background tick ran: flags " + bg);
    check(st2.contains("\"ageMin\":"), "state after a day: " + st2.replaceAll(".*(\"hunger\":\\d+,\"strength\":\\d+).*", "$1"));
    // a backup file: made, the pet replaced by a new egg, then restored from it
    {
      byte[] bk = Core.backup();
      check(bk != null && bk.length > 60 + 280 && bk[0] == 'B' && bk[1] == 'Y' && bk[2] == 'B' && bk[3] == 'K', "backup file made (" + (bk == null ? 0 : bk.length) + " bytes)");
      Core.command("newegg yes");
      check(Core.command("state").contains("\"species\":\"egg\""), "a new egg replaced it");
      byte[] bad = bk.clone(); bad[bad.length - 1] ^= 1;
      check(Core.restore(bad).contains("damaged"), "a damaged backup is refused");
      check(Core.restore(new byte[] {1, 2, 3}).length() > 0, "a file that isn't a backup is refused");
      String rr = Core.restore(bk);
      check(rr.isEmpty() && Core.command("state").contains("\"species\":\"hexmoth\""), "restored from the backup: '" + rr + "'");
    }
    // reload from disk in a "new process": same pet
    Core.save();
    byte[] disk = Files.readAllBytes(Paths.get(dir, "pet.bin"));
    check(disk.length == 280 && disk[8] == 6, "saved pet is the hexmoth");
    System.out.println(fails == 0 ? "ALL OK" : fails + " FAILED");
    System.exit(fails == 0 ? 0 : 1);
  }
}
