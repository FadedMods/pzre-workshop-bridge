"""Exercise all five languages against a disposable launcher install and a layered mod."""
import json, shutil, struct, sys, tempfile
from pathlib import Path
from embedded_fjl import run
from launcher_selection import REPO, RUNTIME

exe, source = (Path(arg).resolve() for arg in sys.argv[1:])
with tempfile.TemporaryDirectory(dir=REPO/'.work') as temp:
    root = Path(temp)
    (root/'pzre').mkdir()
    shutil.copy(source/'pz.exe', root/'pz.exe')
    items = root/'data/items/items.txt'
    items.parent.mkdir(parents=True)
    original = 'Bottle\tfood\tDrink\t1\t0\tBottle\tother=1\n'
    items.write_text(original)
    samples = {
        'textures/ui/game_ui.txt': 'tex Bottle 0 0 10 10\ntext UI_Stock Bottle',
        'radio/media.txt': 'mline\tRM_Test\t1\t2\t3\t-\tBottle',
        'radio/radio.txt': 'line\t1\t2\t3\t-1\t-\tBottle',
        'items/fluids.txt': 'Water\tBottle\t1',
        'vehicles/names.txt': 'Van Bottle',
        'skills/skills.txt': 'trait cold -2 | Bottle | Description',
    }
    for name,line in samples.items():
        path=root/'data'/name
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text(line+'\n')
    (root/'pzre/texts').mkdir()
    (root/'pzre/texts/ui.json').write_text('{"own":{"PZ_Map_You":"You"},"fixed":{}}')
    run(exe,'runtime-install' ,'--fork',root)
    stock = root/'steam/steamapps/common/ProjectZomboid'
    mod = root/'mods/Test'
    mod.mkdir(parents=True)
    (mod/'42').mkdir()
    (mod/'42/mod.info').write_text('name=Test\nid=Test\n')
    def write(base, lang, values):
        folder = base/'media/lua/shared/Translate'/lang
        folder.mkdir(parents=True,exist_ok=True)
        (folder/'UI.json').write_text(json.dumps(values,ensure_ascii=False),encoding='utf8')
    write(stock,'EN',{'RM_Test':'Bottle','RD_Test':'Bottle','UI_trait_cold':'Bottle','IGUI_ItemCat_Food':'Food','Fluid_Container_Bottle':'Bottle','UI_Fallback':'English','UI_Stock':'Stock','UI_Blank':'fallback','UI_Bank':'Bank','UI_River':'Bank','UI_Token':'Count %1'})
    write(mod/'common','EN',{'UI_Mod':'Mod'})
    for code,word in zip(['RU','PL','CN','DE','ES'],['Бутылка','Butelka','瓶子','Flasche','Botella']):
        write(stock,code,{'IGUI_ItemCat_Food':word,'Fluid_Container_Bottle':word,'UI_Stock':word,'RM_Test':word,'RD_Test':word,'UI_trait_cold':word,'IGUI_VehicleNameVan':word,'Fluid_Name_Water':word,'Base.Bottle':word,'UI_Blank':'','UI_Bank':'Financial','UI_River':'Riverbank','UI_Token':'Number %1'})
        write(mod/'common',code,{'UI_Mod':word,'UI_Order':'common'})
        write(mod/'42',code,{'UI_Order':'version'})
        run(exe,'runtime-config','--fork',root,'--mods','Test','--steam',root/'steam','--local',root/'mods','--language',code)
        rows=(root/RUNTIME/'profile.tsv').read_text().splitlines()
        assert 'language\t'+code in rows
        table=Path(next(r.split('\t')[1] for r in rows if r.startswith('translations\t')))
        with table.open('rb') as f:
            magic,count=struct.unpack('<II',f.read(8))
            def read():
                return f.read(struct.unpack('<I',f.read(4))[0]).decode()
            entries={read():read() for _ in range(count)}
        assert entries['UI_Mod']==entries['UI_Stock']==word and entries['UI_Order']=='version'
        assert entries['UI_Fallback']=='English' and entries['UI_Blank']=='fallback'
        overlay=root/next(r.split('\t')[2] for r in rows if r.startswith('asset\tdata/items/items.txt\t'))
        assert overlay.read_text(encoding='utf8')==original.replace('\tBottle\t','\t'+word+'\t')
        assert items.read_text()==original
        for name,line in samples.items():
            asset=root/next(r.split('\t')[2] for r in rows if r.startswith('asset\tdata/'+name+'\t'))
            assert asset.read_text(encoding='utf8')==line.replace('Bottle',word).replace('tex '+word,'tex Bottle')+'\n'
        ui=root/next(r.split('\t')[2] for r in rows if r.startswith('asset\tpzre/texts/ui.json\t'))
        assert json.loads(ui.read_text(encoding='utf8'))['own']['PZ_Map_You']==entries['PZ_Map_You']!='You'
        display=root/next(r.split('\t')[2] for r in rows if r.startswith('asset\tbridge/display.tsv\t'))
        labels=dict(line.split('\t') for line in display.read_text(encoding='utf8').splitlines())
        assert labels['Category: Food']==labels['Category:']+' '+word
        assert all(t in labels['Age: %1 days (stale at %2, rotten at %3)'] for t in ('%1','%2','%3'))
        assert labels['Stock']==labels['Mod']==word
        assert 'Bank' not in labels and 'Count %1' not in labels
        for key in ('Inventory','Ground','SKILLS','Constitution','Survived','XP into the next level','a skill book'):
            assert labels[key] and labels[key]!=key, (code,key)
        print(code,'passed')
