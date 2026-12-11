package zombie.characters.action;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import javax.xml.XMLConstants;
import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.parsers.ParserConfigurationException;
import org.w3c.dom.Element;
import org.xml.sax.SAXException;

/** Java action metadata. The fork evaluates the transitions in its baked animation graph. */
public final class ActionState {
    private final String name;
    private final Set<String> tags = new HashSet<>();
    private final Set<String> childTags = new HashSet<>();
    private final Set<Path> loaded = new HashSet<>();
    public final ArrayList<ActionTransition> transitions = new ArrayList<>();

    ActionState(String name) { this.name = name; }
    public String getName() { return name; }

    public boolean canBeSubstate() { return !tags.isEmpty(); }

    public boolean canHaveSubState(ActionState child) {
        return child != null && child != this && child.tags.stream().anyMatch(childTags::contains);
    }

    public void load(String path) {
        Path directory = Path.of(path).toAbsolutePath().normalize();
        if (!Files.isDirectory(directory) || loaded.contains(directory)) return;
        try (var entries = Files.list(directory)) {
            var factory = DocumentBuilderFactory.newInstance();
            factory.setFeature("http://apache.org/xml/features/disallow-doctype-decl", true);
            factory.setAttribute(XMLConstants.ACCESS_EXTERNAL_DTD, "");
            factory.setAttribute(XMLConstants.ACCESS_EXTERNAL_SCHEMA, "");
            var reader = factory.newDocumentBuilder();
            for (Path file : entries.filter(Files::isRegularFile).filter(ActionState::isXml).sorted().toList()) {
                try (var input = Files.newInputStream(file)) {
                    read(reader.parse(input).getDocumentElement());
                } catch (IOException | SAXException invalid) {
                    System.err.println("Could not load action state metadata " + file + ": " + invalid.getMessage());
                }
            }
            loaded.add(directory);
        } catch (IOException | ParserConfigurationException invalid) {
            System.err.println("Could not load action state directory " + directory + ": " + invalid.getMessage());
        }
    }

    private static boolean isXml(Path file) {
        return file.getFileName().toString().toLowerCase(Locale.ROOT).endsWith(".xml");
    }

    private void read(Element xml) {
        switch (xml.getTagName().toLowerCase(Locale.ROOT)) {
            case "tags" -> readTags(xml, tags);
            case "childtags" -> readTags(xml, childTags);
            case "transition" -> {
                var targets = xml.getElementsByTagName("transitionTo");
                String target = targets.getLength() == 0 ? null : targets.item(0).getTextContent().strip();
                transitions.add(new ActionTransition(target));
            }
            default -> { }
        }
    }

    private static void readTags(Element xml, Set<String> into) {
        var elements = xml.getElementsByTagName("tag");
        for (int i = 0; i < elements.getLength(); i++) {
            String tag = elements.item(i).getTextContent().strip().toLowerCase(Locale.ROOT);
            if (!tag.isEmpty()) into.add(tag);
        }
    }
}
