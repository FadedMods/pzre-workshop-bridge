package zombie.ui;

import zombie.core.Color;

/** Stock text-entry contract, provided by the bridge for the PZ:RE fork. */
public interface UITextEntryInterface {
    boolean isDoingTextEntry();
    void setDoingTextEntry(boolean doing);
    String getUIName();
    boolean isEditable();
    UINineGrid getFrame();
    boolean isIgnoreFirst();
    void setIgnoreFirst(boolean ignore);
    void setSelectingRange(boolean selecting);
    Color getStandardFrameColour();
    void onKeyEnter();
    void onKeyHome();
    void onKeyEnd();
    void onKeyUp();
    void onKeyDown();
    void onKeyLeft();
    void onKeyRight();
    void onKeyDelete();
    void onKeyBack();
    void pasteFromClipboard();
    void copyToClipboard();
    void cutToClipboard();
    void selectAll();
    boolean isTextLimit();
    boolean isOnlyNumbers();
    boolean isOnlyText();
    void onOtherKey(int key);
    void putCharacter(char character);
}
