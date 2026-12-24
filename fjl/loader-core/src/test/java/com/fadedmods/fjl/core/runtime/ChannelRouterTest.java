package com.fadedmods.fjl.core.runtime;
import com.fadedmods.fjl.api.runtime.*;
import org.junit.jupiter.api.*;
import java.util.*;
import java.util.concurrent.atomic.*;
import static org.junit.jupiter.api.Assertions.*;
class ChannelRouterTest {
    Object player=new Object(); AtomicLong time=new AtomicLong(10000); List<String> fromClient=new ArrayList<>(),fromServer=new ArrayList<>();
    List<Map<String,Object>> delivered=new ArrayList<>();
    ChannelRouter server=new ChannelRouter(true,()->{},()->{},(peer,body)->fromServer.add(body),time::get);
    ChannelRouter client=new ChannelRouter(false,()->{},()->{},(peer,body)->fromClient.add(body),time::get);
    Map<String,FJLRuntime.ValueType> schema=Map.of("value",FJLRuntime.ValueType.NUMBER);
    FJLChannel sc,cc;
    @BeforeEach void setup() {
        sc=server.open("test.state",1,schema,peer -> peer==player,(peer,data)->delivered.add(data));
        cc=client.open("test.state",1,schema,peer -> peer==null,(peer,data)->{});
    }
    void handshake() {
        cc.negotiate(null); assertTrue(server.receive(player,fromClient.removeFirst()));
        assertTrue(client.receive(null,fromServer.removeFirst()));assertTrue(cc.isReady(null));assertTrue(sc.isReady(player));
    }
    @Test void negotiationReplayAndReconnect() {
        assertFalse(cc.send(null,Map.of("value",1)));handshake();
        assertTrue(cc.send(null,Map.of("value",2)));String data=fromClient.removeFirst();
        assertTrue(server.receive(player,data));assertFalse(server.receive(player,data));assertEquals(1,delivered.size());
        sc.forget(player);cc.forget(null);assertFalse(server.receive(player,data));handshake();assertFalse(server.receive(player,data));
        cc.send(null,Map.of("value",3));assertTrue(server.receive(player,fromClient.removeFirst()));assertEquals(2,delivered.size());
    }
    @Test void unauthorizedPeersAndWrongSchemasCannotDeliver() {
        cc.negotiate(null);String hello=fromClient.removeFirst();assertFalse(server.receive(new Object(),hello));
        assertFalse(server.receive(null,hello));assertFalse(server.receive(player,hello.replace("\"version\":1","\"version\":2")));
        assertFalse(server.receive(player,hello.replace("\"version\":1","\"version\":1.5")));
        handshake();cc.send(null,Map.of("value",1));String data=fromClient.removeFirst();
        assertFalse(server.receive(player,data.replace("\"value\":1","\"value\":\"wrong\"")));
        assertFalse(server.receive(player,data.replace("\"sequence\":1","\"sequence\":1.5")));
        assertTrue(delivered.isEmpty());
    }
    @Test void budgetsAndPayloadBounds() {
        handshake();int sent=0;for(int i=0;i<100;i++) if(cc.send(null,Map.of("value",i))) sent++;
        assertTrue(sent<=20);assertTrue(sent>0);time.addAndGet(1000);assertTrue(cc.send(null,Map.of("value",1)));
        assertThrows(IllegalArgumentException.class,()->cc.send(null,Map.of("other",1)));
        assertFalse(server.receive(player,"x".repeat(8193)));
        server.reset();assertFalse(sc.isReady(player));cc.close();assertEquals(0,client.size());
    }
}
