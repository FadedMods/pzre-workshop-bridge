package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.runtime.FJLChannel;
import com.fadedmods.fjl.api.runtime.FJLRuntime.ValueType;
import com.google.gson.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.function.*;

/** Bounded, opt-in command channels. Peer identity always comes from PZ's command event. */
public final class ChannelRouter {
    public interface Transport { void send(Object peer, String envelope); }
    private static final Gson JSON = new Gson();
    private final Map<String, Channel> channels = new LinkedHashMap<>();
    private final Runnable checkThread, changed;
    private final LongSupplier clock;
    private final Transport transport;
    private final boolean server;
    private long window; private int received;
    public ChannelRouter(boolean server, Runnable checkThread, Runnable changed, Transport transport, LongSupplier clock) {
        this.server=server; this.checkThread=checkThread; this.changed=changed; this.transport=transport; this.clock=clock;
    }
    public FJLChannel open(String id, int version, Map<String, ValueType> fields,
                           Predicate<Object> authorize, BiConsumer<Object, Map<String,Object>> receiver) {
        checkThread.run();
        if (channels.size()>=64 || channels.containsKey(id) || !id.matches("[a-z0-9_.-]{1,128}") || version<1
                || fields.size()>16 || fields.keySet().stream().anyMatch(k -> !k.matches("[A-Za-z][A-Za-z0-9_]{0,31}")))
            throw new IllegalArgumentException("Invalid, duplicate or excessive channel registration");
        Channel channel=new Channel(id,version,fields,Objects.requireNonNull(authorize),Objects.requireNonNull(receiver));
        channels.put(id,channel); changed.run(); return channel;
    }
    public int size() { return channels.size(); }
    public void reset() { checkThread.run(); channels.values().forEach(c -> c.peers.clear()); }
    public void forget(Object peer) { checkThread.run(); channels.values().forEach(c -> c.peers.remove(peer)); }
    public boolean receive(Object peer, String envelope) {
        checkThread.run();
        if ((server && peer==null) || (!server && peer!=null) || envelope==null || envelope.length()>8192) return false;
        long now=clock.getAsLong(); if (now-window>=1000 || now<window) { window=now; received=0; }
        if (++received>1000) return false;
        try {
            JsonObject packet=JsonParser.parseString(envelope).getAsJsonObject();
            Channel channel=channels.get(packet.get("channel").getAsString());
            if (channel==null || !channel.authorize.test(peer)) return false;
            Peer state=channel.peer(peer); if (state==null || !state.allowReceive(now)) return false;
            if (integer(packet.get("version"))!=channel.version || !channel.schema.equals(packet.get("schema").getAsString())) {
                state.ready=false; return false;
            }
            String kind=packet.get("kind").getAsString();
            if (kind.equals("hello") || kind.equals("ack")) {
                if (kind.equals("ack") && !state.requested) return false;
                String token=packet.get("token").getAsString();
                if(token.length()!=36 || (kind.equals("ack") && !state.token.equals(packet.get("recipient").getAsString()))) return false;
                if(!token.equals(state.remote)) {state.remote=token;state.incoming=0;state.outgoing=0;}
                state.ready=true;
                if (kind.equals("hello") && state.allowSend(now)) channel.transmit(peer,"ack",0,null);
                return true;
            }
            if (!kind.equals("data") || !state.ready) return false;
            if(!state.token.equals(packet.get("recipient").getAsString()) || !Objects.equals(state.remote,packet.get("token").getAsString())) return false;
            long sequence=integer(packet.get("sequence"));
            if (sequence<=state.incoming) return false;
            Map<String,Object> payload=channel.decode(packet.getAsJsonObject("payload"));
            state.incoming=sequence;
            channel.receiver.accept(peer,payload); return true;
        } catch (RuntimeException malformed) { return false; }
    }
    private static long integer(JsonElement value) {
        if (value==null || !value.isJsonPrimitive() || !value.getAsJsonPrimitive().isNumber())
            throw new IllegalArgumentException("Expected integer");
        return value.getAsBigDecimal().longValueExact();
    }
    private static final class Peer {
        final String token=UUID.randomUUID().toString(); String remote;
        boolean ready, requested; long incoming, outgoing, receiveWindow, sendWindow; int received, sent;
        boolean allowReceive(long now) {
            if (now-receiveWindow>=1000 || now<receiveWindow) { receiveWindow=now; received=0; }
            return ++received<=32;
        }
        boolean allowSend(long now) {
            if (now-sendWindow>=1000 || now<sendWindow) { sendWindow=now; sent=0; }
            return ++sent<=20;
        }
    }
    private final class Channel implements FJLChannel {
        final String id, schema; final int version; final Map<String,ValueType> fields;
        final Predicate<Object> authorize; final BiConsumer<Object,Map<String,Object>> receiver;
        final Map<Object,Peer> peers=new IdentityHashMap<>(); boolean closed;
        Channel(String id,int version,Map<String,ValueType> fields,Predicate<Object> authorize,BiConsumer<Object,Map<String,Object>> receiver) {
            this.id=id; this.version=version; this.fields=Map.copyOf(fields); this.authorize=authorize; this.receiver=receiver;
            schema=HexFormat.of().formatHex(VersionedDataStore.digest(JSON.toJson(new TreeMap<>(fields)).getBytes(StandardCharsets.UTF_8)));
        }
        void check(Object peer) {
            checkThread.run(); if (closed) throw new IllegalStateException("Channel closed");
            if (server ? peer==null : peer!=null) throw new IllegalArgumentException("Invalid PZ peer for this side");
        }
        Peer peer(Object peer) {
            Peer state=peers.get(peer);
            if (state==null && peers.size()<128) { state=new Peer(); peers.put(peer,state); }
            return state;
        }
        @Override public void negotiate(Object peer) {
            check(peer); if (!authorize.test(peer)) return;
            Peer state=peer(peer);
            if (state!=null && state.allowSend(clock.getAsLong())) {
                state.requested=true; transmit(peer,"hello",0,null);
            }
        }
        @Override public boolean isReady(Object peer) { check(peer); Peer state=peers.get(peer); return state!=null && state.ready; }
        @Override public boolean send(Object peer,Map<String,Object> payload) {
            check(peer); JsonObject data=JSON.toJsonTree(payload).getAsJsonObject(); decode(data);
            Peer state=peers.get(peer);
            if (state==null || !state.ready || !authorize.test(peer) || !state.allowSend(clock.getAsLong())) return false;
            if (state.outgoing==Long.MAX_VALUE) throw new IllegalStateException("Channel sequence exhausted; reconnect");
            transmit(peer,"data",++state.outgoing,data); return true;
        }
        Map<String,Object> decode(JsonObject data) {
            if (data==null || !data.keySet().equals(fields.keySet())) throw new IllegalArgumentException("Channel payload fields differ");
            Map<String,Object> result=new LinkedHashMap<>();
            for (var field:fields.entrySet()) {
                JsonPrimitive value=data.getAsJsonPrimitive(field.getKey());
                Object decoded=switch (field.getValue()) {
                    case STRING -> {
                        if (!value.isString() || value.getAsString().length()>2048) throw new IllegalArgumentException("Invalid string");
                        yield value.getAsString();
                    }
                    case BOOLEAN -> { if (!value.isBoolean()) throw new IllegalArgumentException("Invalid boolean"); yield value.getAsBoolean(); }
                    case NUMBER -> {
                        if (!value.isNumber() || !Double.isFinite(value.getAsDouble())) throw new IllegalArgumentException("Invalid number");
                        yield value.getAsDouble();
                    }
                };
                result.put(field.getKey(),decoded);
            }
            return Map.copyOf(result);
        }
        void transmit(Object peer,String kind,long sequence,JsonObject payload) {
            JsonObject packet=new JsonObject(); packet.addProperty("channel",id); packet.addProperty("version",version);
            packet.addProperty("schema",schema); packet.addProperty("kind",kind); packet.addProperty("sequence",sequence);
            Peer state=peers.get(peer);packet.addProperty("token",state.token);
            if(state.remote!=null) packet.addProperty("recipient",state.remote);
            if (payload!=null) packet.add("payload",payload);
            String envelope=JSON.toJson(packet);
            if (envelope.getBytes(StandardCharsets.UTF_8).length>8192) throw new IllegalArgumentException("Channel packet exceeds 8 KiB");
            transport.send(peer,envelope);
        }
        @Override public void forget(Object peer) { checkThread.run(); peers.remove(peer); }
        @Override public void close() { checkThread.run(); if (!closed) { closed=true; peers.clear(); channels.remove(id,this); changed.run(); } }
    }
}
