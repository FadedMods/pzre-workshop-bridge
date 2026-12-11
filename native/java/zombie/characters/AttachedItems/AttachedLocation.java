package zombie.characters.AttachedItems;

public final class AttachedLocation {
    protected final AttachedLocationGroup group;
    protected final String id;
    protected String attachmentName;

    public AttachedLocation(AttachedLocationGroup group, String id) {
        this.group = group;
        this.id = id;
    }

    public void setAttachmentName(String name) { attachmentName = name; }
    public String getAttachmentName() { return attachmentName; }
    public String getId() { return id; }
}
