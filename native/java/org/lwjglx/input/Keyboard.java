package org.lwjglx.input;

import java.util.HashMap;
import java.util.Map;

/** Bridge-shadowed LWJGLX Keyboard backed by the fork native SDL2 input state. */
public class Keyboard {
    public static final int CHAR_NONE = 0;
    public static final int KEY_NONE = 0;
    public static final int KEY_ESCAPE = 1;
    public static final int KEY_1 = 2;
    public static final int KEY_2 = 3;
    public static final int KEY_3 = 4;
    public static final int KEY_4 = 5;
    public static final int KEY_5 = 6;
    public static final int KEY_6 = 7;
    public static final int KEY_7 = 8;
    public static final int KEY_8 = 9;
    public static final int KEY_9 = 10;
    public static final int KEY_0 = 11;
    public static final int KEY_MINUS = 12;
    public static final int KEY_EQUALS = 13;
    public static final int KEY_BACK = 14;
    public static final int KEY_TAB = 15;
    public static final int KEY_Q = 16;
    public static final int KEY_W = 17;
    public static final int KEY_E = 18;
    public static final int KEY_R = 19;
    public static final int KEY_T = 20;
    public static final int KEY_Y = 21;
    public static final int KEY_U = 22;
    public static final int KEY_I = 23;
    public static final int KEY_O = 24;
    public static final int KEY_P = 25;
    public static final int KEY_LBRACKET = 26;
    public static final int KEY_RBRACKET = 27;
    public static final int KEY_RETURN = 28;
    public static final int KEY_LCONTROL = 29;
    public static final int KEY_A = 30;
    public static final int KEY_S = 31;
    public static final int KEY_D = 32;
    public static final int KEY_F = 33;
    public static final int KEY_G = 34;
    public static final int KEY_H = 35;
    public static final int KEY_J = 36;
    public static final int KEY_K = 37;
    public static final int KEY_L = 38;
    public static final int KEY_SEMICOLON = 39;
    public static final int KEY_APOSTROPHE = 40;
    public static final int KEY_GRAVE = 41;
    public static final int KEY_LSHIFT = 42;
    public static final int KEY_BACKSLASH = 43;
    public static final int KEY_Z = 44;
    public static final int KEY_X = 45;
    public static final int KEY_C = 46;
    public static final int KEY_V = 47;
    public static final int KEY_B = 48;
    public static final int KEY_N = 49;
    public static final int KEY_M = 50;
    public static final int KEY_COMMA = 51;
    public static final int KEY_PERIOD = 52;
    public static final int KEY_SLASH = 53;
    public static final int KEY_RSHIFT = 54;
    public static final int KEY_MULTIPLY = 55;
    public static final int KEY_LMENU = 56;
    public static final int KEY_SPACE = 57;
    public static final int KEY_CAPITAL = 58;
    public static final int KEY_F1 = 59;
    public static final int KEY_F2 = 60;
    public static final int KEY_F3 = 61;
    public static final int KEY_F4 = 62;
    public static final int KEY_F5 = 63;
    public static final int KEY_F6 = 64;
    public static final int KEY_F7 = 65;
    public static final int KEY_F8 = 66;
    public static final int KEY_F9 = 67;
    public static final int KEY_F10 = 68;
    public static final int KEY_NUMLOCK = 69;
    public static final int KEY_SCROLL = 70;
    public static final int KEY_NUMPAD7 = 71;
    public static final int KEY_NUMPAD8 = 72;
    public static final int KEY_NUMPAD9 = 73;
    public static final int KEY_SUBTRACT = 74;
    public static final int KEY_NUMPAD4 = 75;
    public static final int KEY_NUMPAD5 = 76;
    public static final int KEY_NUMPAD6 = 77;
    public static final int KEY_ADD = 78;
    public static final int KEY_NUMPAD1 = 79;
    public static final int KEY_NUMPAD2 = 80;
    public static final int KEY_NUMPAD3 = 81;
    public static final int KEY_NUMPAD0 = 82;
    public static final int KEY_DECIMAL = 83;
    public static final int KEY_F11 = 87;
    public static final int KEY_F12 = 88;
    public static final int KEY_F13 = 100;
    public static final int KEY_F14 = 101;
    public static final int KEY_F15 = 102;
    public static final int KEY_F16 = 103;
    public static final int KEY_F17 = 104;
    public static final int KEY_F18 = 105;
    public static final int KEY_KANA = 112;
    public static final int KEY_F19 = 113;
    public static final int KEY_CONVERT = 121;
    public static final int KEY_NOCONVERT = 123;
    public static final int KEY_YEN = 125;
    public static final int KEY_NUMPADEQUALS = 141;
    public static final int KEY_CIRCUMFLEX = 144;
    public static final int KEY_AT = 145;
    public static final int KEY_COLON = 146;
    public static final int KEY_UNDERLINE = 147;
    public static final int KEY_KANJI = 148;
    public static final int KEY_STOP = 149;
    public static final int KEY_AX = 150;
    public static final int KEY_UNLABELED = 151;
    public static final int KEY_NUMPADENTER = 156;
    public static final int KEY_RCONTROL = 157;
    public static final int KEY_SECTION = 167;
    public static final int KEY_NUMPADCOMMA = 179;
    public static final int KEY_DIVIDE = 181;
    public static final int KEY_SYSRQ = 183;
    public static final int KEY_RMENU = 184;
    public static final int KEY_FUNCTION = 196;
    public static final int KEY_PAUSE = 197;
    public static final int KEY_HOME = 199;
    public static final int KEY_UP = 200;
    public static final int KEY_PRIOR = 201;
    public static final int KEY_LEFT = 203;
    public static final int KEY_RIGHT = 205;
    public static final int KEY_END = 207;
    public static final int KEY_DOWN = 208;
    public static final int KEY_NEXT = 209;
    public static final int KEY_INSERT = 210;
    public static final int KEY_DELETE = 211;
    public static final int KEY_CLEAR = 218;
    public static final int KEY_LMETA = 219;
    public static final int KEY_LWIN = 219;
    public static final int KEY_RMETA = 220;
    public static final int KEY_RWIN = 220;
    public static final int KEY_APPS = 221;
    public static final int KEY_POWER = 222;
    public static final int KEY_SLEEP = 223;
    public static final int KEYBOARD_SIZE = 256;
    private static final int KEY_COUNT = 256;
    private static final boolean[] keyDown = new boolean[KEY_COUNT];
    private static final String[] keyNames = new String[KEY_COUNT];
    private static final Map<String, Integer> keyMap = new HashMap<>(256);
    private static boolean repeatEvents;
    private static boolean created = true;
    private static int eventKey;
    private static boolean eventState;
    private static long eventNanos;

    static { initKeyNames(); }

    public Keyboard() {}

    public static void initKeyNames() {
        keyNames[0] = "NONE"; keyMap.put("NONE", 0);
        keyNames[1] = "ESCAPE"; keyMap.put("ESCAPE", 1);
        keyNames[2] = "1"; keyMap.put("1", 2);
        keyNames[3] = "2"; keyMap.put("2", 3);
        keyNames[4] = "3"; keyMap.put("3", 4);
        keyNames[5] = "4"; keyMap.put("4", 5);
        keyNames[6] = "5"; keyMap.put("5", 6);
        keyNames[7] = "6"; keyMap.put("6", 7);
        keyNames[8] = "7"; keyMap.put("7", 8);
        keyNames[9] = "8"; keyMap.put("8", 9);
        keyNames[10] = "9"; keyMap.put("9", 10);
        keyNames[11] = "0"; keyMap.put("0", 11);
        keyNames[12] = "MINUS"; keyMap.put("MINUS", 12);
        keyNames[13] = "EQUALS"; keyMap.put("EQUALS", 13);
        keyNames[14] = "BACK"; keyMap.put("BACK", 14);
        keyNames[15] = "TAB"; keyMap.put("TAB", 15);
        keyNames[16] = "Q"; keyMap.put("Q", 16);
        keyNames[17] = "W"; keyMap.put("W", 17);
        keyNames[18] = "E"; keyMap.put("E", 18);
        keyNames[19] = "R"; keyMap.put("R", 19);
        keyNames[20] = "T"; keyMap.put("T", 20);
        keyNames[21] = "Y"; keyMap.put("Y", 21);
        keyNames[22] = "U"; keyMap.put("U", 22);
        keyNames[23] = "I"; keyMap.put("I", 23);
        keyNames[24] = "O"; keyMap.put("O", 24);
        keyNames[25] = "P"; keyMap.put("P", 25);
        keyNames[26] = "LBRACKET"; keyMap.put("LBRACKET", 26);
        keyNames[27] = "RBRACKET"; keyMap.put("RBRACKET", 27);
        keyNames[28] = "RETURN"; keyMap.put("RETURN", 28);
        keyNames[29] = "LCONTROL"; keyMap.put("LCONTROL", 29);
        keyNames[30] = "A"; keyMap.put("A", 30);
        keyNames[31] = "S"; keyMap.put("S", 31);
        keyNames[32] = "D"; keyMap.put("D", 32);
        keyNames[33] = "F"; keyMap.put("F", 33);
        keyNames[34] = "G"; keyMap.put("G", 34);
        keyNames[35] = "H"; keyMap.put("H", 35);
        keyNames[36] = "J"; keyMap.put("J", 36);
        keyNames[37] = "K"; keyMap.put("K", 37);
        keyNames[38] = "L"; keyMap.put("L", 38);
        keyNames[39] = "SEMICOLON"; keyMap.put("SEMICOLON", 39);
        keyNames[40] = "APOSTROPHE"; keyMap.put("APOSTROPHE", 40);
        keyNames[41] = "GRAVE"; keyMap.put("GRAVE", 41);
        keyNames[42] = "LSHIFT"; keyMap.put("LSHIFT", 42);
        keyNames[43] = "BACKSLASH"; keyMap.put("BACKSLASH", 43);
        keyNames[44] = "Z"; keyMap.put("Z", 44);
        keyNames[45] = "X"; keyMap.put("X", 45);
        keyNames[46] = "C"; keyMap.put("C", 46);
        keyNames[47] = "V"; keyMap.put("V", 47);
        keyNames[48] = "B"; keyMap.put("B", 48);
        keyNames[49] = "N"; keyMap.put("N", 49);
        keyNames[50] = "M"; keyMap.put("M", 50);
        keyNames[51] = "COMMA"; keyMap.put("COMMA", 51);
        keyNames[52] = "PERIOD"; keyMap.put("PERIOD", 52);
        keyNames[53] = "SLASH"; keyMap.put("SLASH", 53);
        keyNames[54] = "RSHIFT"; keyMap.put("RSHIFT", 54);
        keyNames[55] = "MULTIPLY"; keyMap.put("MULTIPLY", 55);
        keyNames[56] = "LMENU"; keyMap.put("LMENU", 56);
        keyNames[57] = "SPACE"; keyMap.put("SPACE", 57);
        keyNames[58] = "CAPITAL"; keyMap.put("CAPITAL", 58);
        keyNames[59] = "F1"; keyMap.put("F1", 59);
        keyNames[60] = "F2"; keyMap.put("F2", 60);
        keyNames[61] = "F3"; keyMap.put("F3", 61);
        keyNames[62] = "F4"; keyMap.put("F4", 62);
        keyNames[63] = "F5"; keyMap.put("F5", 63);
        keyNames[64] = "F6"; keyMap.put("F6", 64);
        keyNames[65] = "F7"; keyMap.put("F7", 65);
        keyNames[66] = "F8"; keyMap.put("F8", 66);
        keyNames[67] = "F9"; keyMap.put("F9", 67);
        keyNames[68] = "F10"; keyMap.put("F10", 68);
        keyNames[69] = "NUMLOCK"; keyMap.put("NUMLOCK", 69);
        keyNames[70] = "SCROLL"; keyMap.put("SCROLL", 70);
        keyNames[71] = "NUMPAD7"; keyMap.put("NUMPAD7", 71);
        keyNames[72] = "NUMPAD8"; keyMap.put("NUMPAD8", 72);
        keyNames[73] = "NUMPAD9"; keyMap.put("NUMPAD9", 73);
        keyNames[74] = "SUBTRACT"; keyMap.put("SUBTRACT", 74);
        keyNames[75] = "NUMPAD4"; keyMap.put("NUMPAD4", 75);
        keyNames[76] = "NUMPAD5"; keyMap.put("NUMPAD5", 76);
        keyNames[77] = "NUMPAD6"; keyMap.put("NUMPAD6", 77);
        keyNames[78] = "ADD"; keyMap.put("ADD", 78);
        keyNames[79] = "NUMPAD1"; keyMap.put("NUMPAD1", 79);
        keyNames[80] = "NUMPAD2"; keyMap.put("NUMPAD2", 80);
        keyNames[81] = "NUMPAD3"; keyMap.put("NUMPAD3", 81);
        keyNames[82] = "NUMPAD0"; keyMap.put("NUMPAD0", 82);
        keyNames[83] = "DECIMAL"; keyMap.put("DECIMAL", 83);
        keyNames[87] = "F11"; keyMap.put("F11", 87);
        keyNames[88] = "F12"; keyMap.put("F12", 88);
        keyNames[100] = "F13"; keyMap.put("F13", 100);
        keyNames[101] = "F14"; keyMap.put("F14", 101);
        keyNames[102] = "F15"; keyMap.put("F15", 102);
        keyNames[103] = "F16"; keyMap.put("F16", 103);
        keyNames[104] = "F17"; keyMap.put("F17", 104);
        keyNames[105] = "F18"; keyMap.put("F18", 105);
        keyNames[112] = "KANA"; keyMap.put("KANA", 112);
        keyNames[113] = "F19"; keyMap.put("F19", 113);
        keyNames[121] = "CONVERT"; keyMap.put("CONVERT", 121);
        keyNames[123] = "NOCONVERT"; keyMap.put("NOCONVERT", 123);
        keyNames[125] = "YEN"; keyMap.put("YEN", 125);
        keyNames[141] = "NUMPADEQUALS"; keyMap.put("NUMPADEQUALS", 141);
        keyNames[144] = "CIRCUMFLEX"; keyMap.put("CIRCUMFLEX", 144);
        keyNames[145] = "AT"; keyMap.put("AT", 145);
        keyNames[146] = "COLON"; keyMap.put("COLON", 146);
        keyNames[147] = "UNDERLINE"; keyMap.put("UNDERLINE", 147);
        keyNames[148] = "KANJI"; keyMap.put("KANJI", 148);
        keyNames[149] = "STOP"; keyMap.put("STOP", 149);
        keyNames[150] = "AX"; keyMap.put("AX", 150);
        keyNames[151] = "UNLABELED"; keyMap.put("UNLABELED", 151);
        keyNames[156] = "NUMPADENTER"; keyMap.put("NUMPADENTER", 156);
        keyNames[157] = "RCONTROL"; keyMap.put("RCONTROL", 157);
        keyNames[167] = "SECTION"; keyMap.put("SECTION", 167);
        keyNames[179] = "NUMPADCOMMA"; keyMap.put("NUMPADCOMMA", 179);
        keyNames[181] = "DIVIDE"; keyMap.put("DIVIDE", 181);
        keyNames[183] = "SYSRQ"; keyMap.put("SYSRQ", 183);
        keyNames[184] = "RMENU"; keyMap.put("RMENU", 184);
        keyNames[196] = "FUNCTION"; keyMap.put("FUNCTION", 196);
        keyNames[197] = "PAUSE"; keyMap.put("PAUSE", 197);
        keyNames[199] = "HOME"; keyMap.put("HOME", 199);
        keyNames[200] = "UP"; keyMap.put("UP", 200);
        keyNames[201] = "PRIOR"; keyMap.put("PRIOR", 201);
        keyNames[203] = "LEFT"; keyMap.put("LEFT", 203);
        keyNames[205] = "RIGHT"; keyMap.put("RIGHT", 205);
        keyNames[207] = "END"; keyMap.put("END", 207);
        keyNames[208] = "DOWN"; keyMap.put("DOWN", 208);
        keyNames[209] = "NEXT"; keyMap.put("NEXT", 209);
        keyNames[210] = "INSERT"; keyMap.put("INSERT", 210);
        keyNames[211] = "DELETE"; keyMap.put("DELETE", 211);
        keyNames[218] = "CLEAR"; keyMap.put("CLEAR", 218);
        keyNames[219] = "LMETA"; keyMap.put("LMETA", 219);
        keyNames[219] = "LWIN"; keyMap.put("LWIN", 219);
        keyNames[220] = "RMETA"; keyMap.put("RMETA", 220);
        keyNames[220] = "RWIN"; keyMap.put("RWIN", 220);
        keyNames[221] = "APPS"; keyMap.put("APPS", 221);
        keyNames[222] = "POWER"; keyMap.put("POWER", 222);
        keyNames[223] = "SLEEP"; keyMap.put("SLEEP", 223);
    }

    public static void updateNativeState(byte[] states) {
        if (states == null) return;
        int n = Math.min(states.length, KEY_COUNT);
        for (int i = 0; i < n; i++) keyDown[i] = states[i] != 0;
    }

    public static boolean isKeyDown(int key) {
        return key >= 0 && key < KEY_COUNT && keyDown[key];
    }

    public static void poll() {}
    public static void create() { created = true; }
    public static void destroy() { created = false; }
    public static boolean isCreated() { return created; }
    public static void addKeyEvent(int key, int action) {
        if (key >= 0 && key < KEY_COUNT) keyDown[key] = action != 0;
    }
    public static void addCharEvent(char c) {}
    public static void enableRepeatEvents(boolean enable) { repeatEvents = enable; }
    public static boolean areRepeatEventsEnabled() { return repeatEvents; }
    public static boolean isRepeatEvent() { return false; }
    public static boolean next() { return false; }
    public static int getEventKey() { return eventKey; }
    public static char getEventCharacter() { return 0; }
    public static boolean getEventKeyState() { return eventState; }
    public static long getEventNanoseconds() { return eventNanos; }
    public static String getKeyName(int key) {
        return (key >= 0 && key < KEY_COUNT && keyNames[key] != null) ? keyNames[key] : "NONE";
    }
    public static int getKeyIndex(String name) {
        if (name == null) return KEY_NONE;
        Integer v = keyMap.get(name);
        return v != null ? v : KEY_NONE;
    }
}
