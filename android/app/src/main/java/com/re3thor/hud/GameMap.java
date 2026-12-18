package com.re3thor.hud;

import android.graphics.Path;
import android.graphics.RectF;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Map;

/**
 * gamemap.json from tools/export_gamemap.py: the game's own map (MAP_U.MAP), as rectangles in
 * map pixels, plus which map entry each room id uses. Coordinates are map pixels throughout.
 */
final class GameMap {
    static final class Entry {
        /** Map pixel (mx, my) shows world point (wx, wz) of the room; null if unknown. */
        int[] anchor;
        Path floor = new Path(), edge = new Path(), detail = new Path();
        RectF bounds = new RectF();
        boolean hasBounds;
        /** Its floor (0 the first) in a set that holds several floors in one picture
         *  (the police station's 1F and 2F); 0 otherwise. */
        int level;
    }

    /** A door icon of the game's map: its own pixels (a bar across the doorway: upright, flat
     *  or diagonal) and their bounds. */
    static final class DoorIcon {
        final Path path = new Path();
        final RectF bounds = new RectF();
        int level;
    }

    static final class Set {
        int index, scale;
        /** The door icons of all the set's rooms. */
        List<DoorIcon> doorIcons = new ArrayList<>();
        RectF bounds;
        Path backdrop = new Path();
        Map<String, Entry> entries = new HashMap<>();
        /** Largest first, so rooms that sit inside a bigger one (R100 inside R101) stay visible. */
        List<Entry> drawOrder = new ArrayList<>();
    }

    static final class Link {
        Set set; Entry entry; String name;
        /** False when the room's coordinates don't match the entry's anchor: show the room, not a dot. */
        boolean positioned = true;
    }

    final List<Set> sets = new ArrayList<>();
    final Map<String, Link> links = new HashMap<>();

    static GameMap parse(String json) throws Exception {
        GameMap g = new GameMap();
        JSONObject root = new JSONObject(json);
        JSONArray ss = root.getJSONArray("sets");
        for (int i = 0; i < ss.length(); i++) {
            JSONObject o = ss.getJSONObject(i);
            Set s = new Set();
            s.index = o.getInt("set");
            s.scale = o.getInt("scale");
            JSONArray b = o.getJSONArray("bounds");
            s.bounds = new RectF(b.getInt(0), b.getInt(1), b.getInt(2), b.getInt(3));
            addRects(s.backdrop, o.getJSONArray("backdrop"), null);
            JSONObject rooms = o.getJSONObject("rooms");
            for (Iterator<String> it = rooms.keys(); it.hasNext(); ) {
                String key = it.next();
                JSONObject r = rooms.getJSONObject(key);
                Entry e = new Entry();
                JSONArray a = r.optJSONArray("anchor");
                if (a != null) e.anchor = new int[]{a.getInt(0), a.getInt(1), a.getInt(2), a.getInt(3)};
                e.level = r.optInt("level", 0);                     // older files have none
                addRects(e.floor, r.getJSONArray("floor"), e);
                addRects(e.edge, r.getJSONArray("edge"), e);
                addRects(e.detail, r.getJSONArray("detail"), e);
                JSONArray icons = r.optJSONArray("door_icons");     // older files have none
                if (icons != null) for (int k = 0; k < icons.length(); k++) {
                    DoorIcon d = new DoorIcon();
                    Entry box = new Entry();
                    addRects(d.path, icons.getJSONArray(k), box);
                    if (!box.hasBounds) continue;
                    d.bounds.set(box.bounds);
                    d.level = e.level;
                    s.doorIcons.add(d);
                }
                s.entries.put(key, e);
            }
            s.drawOrder.addAll(s.entries.values());
            s.drawOrder.sort((p, q) -> Float.compare(area(q), area(p)));
            g.sets.add(s);
        }
        JSONObject names = root.optJSONObject("names");
        JSONObject ls = root.getJSONObject("links");
        for (Iterator<String> it = ls.keys(); it.hasNext(); ) {
            String id = it.next();
            JSONArray l = ls.getJSONArray(id);
            Set s = g.findSet(l.getInt(0));
            Entry e = s == null ? null : s.entries.get(l.getString(1));
            if (e == null) continue;
            Link link = new Link();
            link.set = s;
            link.entry = e;
            link.positioned = l.length() < 3 || l.getInt(2) != 0;
            // the map file's own names (made on the PC) first, then RoomNames'
            link.name = names != null ? names.optString(id, null) : null;
            if (link.name == null || link.name.isEmpty()) link.name = RoomNames.get(id);
            g.links.put(id, link);
        }
        return g;
    }

    private static float area(Entry e) {
        return e.hasBounds ? e.bounds.width() * e.bounds.height() : 0;
    }

    private Set findSet(int index) {
        for (Set s : sets) if (s.index == index) return s;
        return null;
    }

    private static void addRects(Path p, JSONArray v, Entry grow) throws Exception {
        for (int k = 0; k + 3 < v.length(); k += 4) {
            float x = v.getInt(k), y = v.getInt(k + 1), w = v.getInt(k + 2), h = v.getInt(k + 3);
            p.addRect(x, y, x + w, y + h, Path.Direction.CW);
            if (grow != null) {
                if (grow.hasBounds) grow.bounds.union(x, y, x + w, y + h);
                else { grow.bounds.set(x, y, x + w, y + h); grow.hasBounds = true; }
            }
        }
    }

    /** Player position in map pixels, or null when it can't be placed reliably. */
    static float[] toMap(Link l, int x, int z) {
        int[] a = l.entry.anchor;
        if (a == null || !l.positioned) return null;
        return new float[]{a[0] + (x - a[2]) / (float) l.set.scale, a[1] - (z - a[3]) / (float) l.set.scale};
    }
}
