package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.runtime.FJLSpatialIndex;
import java.util.*;

public final class SpatialIndex<T> implements FJLSpatialIndex<T> {
    private record Cell(int x, int y) {}
    private final int cellSize, capacity;
    private final Runnable checkThread;
    private final Map<Long, Hit<T>> entries = new HashMap<>();
    private final Map<Cell, Map<Long, Hit<T>>> cells = new HashMap<>();

    public SpatialIndex(int cellSize, int capacity, Runnable checkThread) {
        if (cellSize < 1 || cellSize > 1024 || capacity < 1 || capacity > 1_000_000)
            throw new IllegalArgumentException("Invalid index cell size/capacity");
        this.cellSize = cellSize; this.capacity = capacity; this.checkThread = checkThread;
    }
    private int coordinate(double value) {
        double coordinate = Math.floor(value / cellSize);
        if (!Double.isFinite(value) || coordinate < Integer.MIN_VALUE || coordinate > Integer.MAX_VALUE)
            throw new IllegalArgumentException("Invalid coordinate");
        return (int) coordinate;
    }
    private Cell cell(double x, double y) { return new Cell(coordinate(x), coordinate(y)); }
    @Override public void put(long id, double x, double y, int z, T value) {
        checkThread.run(); Cell cell = cell(x, y); Objects.requireNonNull(value);
        if (!entries.containsKey(id) && entries.size() >= capacity) throw new IllegalStateException("Index capacity reached");
        remove(id);
        Hit<T> hit = new Hit<>(id, x, y, z, value);
        entries.put(id, hit); cells.computeIfAbsent(cell, ignored -> new LinkedHashMap<>()).put(id, hit);
    }
    @Override public boolean remove(long id) {
        checkThread.run(); Hit<T> previous = entries.remove(id);
        if (previous == null) return false;
        Cell cell = cell(previous.x(), previous.y()); Map<Long, Hit<T>> bucket = cells.get(cell);
        bucket.remove(id); if (bucket.isEmpty()) cells.remove(cell); return true;
    }
    @Override public int removeCell(int x, int y) {
        checkThread.run(); var bucket = cells.remove(new Cell(x, y));
        if (bucket == null) return 0;
        bucket.keySet().forEach(entries::remove); return bucket.size();
    }
    @Override public List<Hit<T>> nearby(double x, double y, int z, double radius, int limit) {
        checkThread.run();
        if (!Double.isFinite(radius) || radius < 0 || limit < 1 || limit > 10_000)
            throw new IllegalArgumentException("Invalid radius/limit");
        int minX = coordinate(x-radius), maxX = coordinate(x+radius);
        int minY = coordinate(y-radius), maxY = coordinate(y+radius);
        long width = (long) maxX-minX+1, height = (long) maxY-minY+1;
        if (width > 4096 || height > 4096 || width*height > 4096)
            throw new IllegalArgumentException("Query exceeds 4096 cells; split the work");
        List<Hit<T>> result = new ArrayList<>(); double squared = radius*radius;
        for (long cx=minX; cx<=maxX; cx++) for (long cy=minY; cy<=maxY; cy++) {
            var bucket = cells.get(new Cell((int) cx, (int) cy)); if (bucket == null) continue;
            for (Hit<T> hit : bucket.values()) {
                double dx=hit.x()-x, dy=hit.y()-y;
                if (hit.z()==z && dx*dx+dy*dy<=squared) {
                    result.add(hit); if (result.size()==limit) return List.copyOf(result);
                }
            }
        }
        return List.copyOf(result);
    }
    @Override public int size() { checkThread.run(); return entries.size(); }
    @Override public void clear() { checkThread.run(); entries.clear(); cells.clear(); }
}
