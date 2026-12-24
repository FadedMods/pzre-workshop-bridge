package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterBroadcastGenre extends zombie.audio.FMODLocalParameter {
    private zombie.audio.parameters.ParameterBroadcastGenre.BroadcastGenre genre;
    public ParameterBroadcastGenre() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setValue(zombie.audio.parameters.ParameterBroadcastGenre.BroadcastGenre p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum BroadcastGenre {
        Generic, News, EntertainmentNews, Drama, KidsShow, Sports, MilitaryRadio, AmateurRadio, Commercial, MusicDJ, GenericVoices, FranticMilitary;
        public int getValue() { return 0; }
    }
}
