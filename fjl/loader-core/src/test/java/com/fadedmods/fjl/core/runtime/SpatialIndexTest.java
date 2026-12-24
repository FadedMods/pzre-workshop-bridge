package com.fadedmods.fjl.core.runtime;
import org.junit.jupiter.api.Test;
import java.util.*;
import static org.junit.jupiter.api.Assertions.*;
class SpatialIndexTest {
    @Test void movingEntriesAndCellUnloadsMatchReference() {
        var index=new SpatialIndex<Long>(16,2000,()->{}); Map<Long,double[]> reference=new HashMap<>(); Random random=new Random(12345);
        for(int step=0;step<5000;step++) {
            long id=random.nextInt(2000); double x=random.nextDouble()*512-256,y=random.nextDouble()*512-256; int z=random.nextInt(3);
            index.put(id,x,y,z,id); reference.put(id,new double[]{x,y,z});
            if(step%7==0) {index.remove(id);reference.remove(id);}
            if(step%31==0) {
                int cx=(int)Math.floor(x/16),cy=(int)Math.floor(y/16);
                int expected=(int)reference.values().stream().filter(p -> Math.floor(p[0]/16)==cx && Math.floor(p[1]/16)==cy).count();
                assertEquals(expected,index.removeCell(cx,cy)); reference.values().removeIf(p -> Math.floor(p[0]/16)==cx && Math.floor(p[1]/16)==cy);
            }
            if(step%10==0) {
                Set<Long> expected=new HashSet<>(); reference.forEach((key,p) -> {if(p[2]==z && Math.pow(p[0]-x,2)+Math.pow(p[1]-y,2)<=900) expected.add(key);});
                Set<Long> actual=new HashSet<>(); index.nearby(x,y,z,30,10000).forEach(hit -> actual.add(hit.id())); assertEquals(expected,actual);
            }
        }
        assertEquals(reference.size(),index.size());index.clear();assertEquals(0,index.size());
    }
    @Test void limitsAndBoundaryCoordinates() {
        var index=new SpatialIndex<String>(10,2,()->{});index.put(1,-0.1,-0.1,0,"a");index.put(2,0,0,0,"b");
        assertEquals(1,index.removeCell(-1,-1));assertEquals(1,index.nearby(0,0,0,0,10).size());
        index.put(3,10,10,0,"c");assertThrows(IllegalStateException.class,()->index.put(4,0,0,0,"d"));
        assertThrows(IllegalArgumentException.class,()->index.nearby(0,0,0,10000,10));
        assertThrows(IllegalArgumentException.class,()->index.put(2,Double.NaN,0,0,"bad"));
        assertEquals(2,index.size());
    }
}
