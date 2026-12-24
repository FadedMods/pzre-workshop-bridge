package zombie.ui;

public enum UIFont {
    Small(16), Medium(22), Large(28), Massive(42),
    MainMenu1(28), MainMenu2(20), Cred1(20), Cred2(14),
    NewSmall(14), NewMedium(18), NewLarge(24),
    Code(14), CodeSmall(12), CodeMedium(14), CodeLarge(16),
    MediumNew(18), AutoNormSmall(14), AutoNormMedium(18), AutoNormLarge(24),
    Dialogue(18), Intro(22), Handwritten(18), DebugConsole(13),
    Title(46), SdfRegular(16), SdfBold(16), SdfItalic(16), SdfBoldItalic(16);

    final int size;

    UIFont(int size) {
        this.size = size;
    }
}
