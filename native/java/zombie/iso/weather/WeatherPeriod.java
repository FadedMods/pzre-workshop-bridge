package zombie.iso.weather;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class WeatherPeriod {
    public WeatherPeriod() { }
    public zombie.iso.weather.WeatherPeriod.WeatherStage getCurrentStage() { return null; }
    public float getCurrentStrength() { return 0; }
    public double getDuration() { return 0; }
    public zombie.iso.weather.ClimateManager.AirFront getFrontCache() { return null; }
    public float getTotalProgress() { return 0; }
    public java.util.ArrayList getWeatherStages() { return null; }
    public boolean isRunning() { return false; }
    public boolean isThunderStorm() { return false; }
    public boolean isTropicalStorm() { return false; }
    public enum StrLerpVal {
        Entry, Target, NextTarget, None;
        public int getValue() { return 0; }
    }
    public static class WeatherStage {
        protected WeatherStage previousStage;
        protected WeatherStage nextStage;
        protected int stageId;
        protected float entryStrength;
        protected float exitStrength;
        protected float targetStrength;
        protected StrLerpVal lerpMidVal;
        protected StrLerpVal lerpEndVal;
        protected boolean hasStartedCloud;
        protected float fogStrength;
        protected float linearT;
        protected float parabolicT;
        protected boolean isCycleFirstHalf;
        protected boolean creationFinished;
        protected String modId;

        public WeatherStage() { }
        public WeatherStage(int id) { stageId = id; }
        public double getStageDuration() { return 0; }
        public int getStageID() { return stageId; }
        public double getStageStart() { return 0; }
        public float getStageCurrentStrength() { return targetStrength; }
    }
}
