package zombie.core.skinnedmodel.visual;

import zombie.core.skinnedmodel.model.Model;
import zombie.scripting.objects.ModelScript;

/** Visual state for a mounted or led animal. */
public class AnimalVisual {
    public Model getModel() { return new Model(); }

    public ModelScript getModelScript() { return new ModelScript(); }
}
