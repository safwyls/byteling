package dev.byteling.app.nativecore;
public class Core {
  public static native void init(String dir, long now, int tz);
  public static native int frame(Object bitmap, boolean press, boolean dbl, boolean clear, float hold, boolean tiltL, boolean tiltR, float jolt, long ms, long now, int tz);
  public static native void save();
  public static native void setStepsAvailable(boolean on);
  public static native int addSteps(long steps, long now);
  public static native boolean giftOut(long uid, int item);
  public static native void setWeather(int code, float tempC, boolean isDay, String place);
  public static native void setPeers(String text, boolean boardConnected);
  public static native void linkChallenged(long uid, int species, int strength, int effort, int power, int stage, String name, long seed);
  public static native void giftReceived(String from, int item);
  public static native String linkCard();
  public static native void linkBattle(int species, int strength, int effort, int power, String name, long seed, boolean iAmA);
  public static native void linkDeclined();
  public static native String command(String line);
  public static native String pollEvents();
  public static native String fighter();
  public static native String cantBattleReason();
  public static native long duelSeed();
  public static native int[] sheetFrame(String name, int frame);
  public static native String speciesSheet(int species);
  public static native String checkSprite(String name, byte[] data);
  public static native void forgetSheet(String name);
  public static native int[] builtinInfo(String name);
  public static native int backgroundTick(String dir, long now, int tz);
  public static native String petName();
  public static native int[] framePixels();
}
