package com.fadedmods.fjl.api.runtime;

import java.util.List;

/** Caller-maintained index of registered entities; never scans the world. Confined to the game thread. */
public interface FJLSpatialIndex<T> {
    record Hit<T>(long id, double x, double y, int z, T value) {}
    void put(long id, double x, double y, int z, T value);
    boolean remove(long id);
    /** Coordinates use this index's cellSize, not an assumed PZ chunk size. */
    int removeCell(int cellX, int cellY);
    List<Hit<T>> nearby(double x, double y, int z, double radius, int limit);
    int size();
    void clear();
}
