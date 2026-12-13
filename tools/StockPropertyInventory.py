"""Refresh the IsoPropertyType -> sprite key table from an installed stock game jar."""
import argparse
from pathlib import Path
import json
import re
import subprocess

p=argparse.ArgumentParser(description=__doc__)
p.add_argument("jar", type=Path)
p.add_argument("--javap",default="javap")
p.add_argument("--out",type=Path,default=Path("native/stock_properties.inc"))
args=p.parse_args()
result=subprocess.run([args.javap,"-p","-c","-classpath",str(args.jar),
                       "zombie.core.properties.IsoPropertyType"],check=True,capture_output=True,text=True)
entries=[]
strings=[]
for line in result.stdout.splitlines():
    if "// String " in line:
        strings.append(line.split("// String ",1)[1].strip())
    match=re.search(r"putstatic.*// Field (\w+):Lzombie/core/properties/IsoPropertyType;",line)
    if match:
        if len(strings)<2 or match[1]!=strings[-2]:
            raise ValueError("Unexpected enum constructor for "+match[1])
        entries.append((match[1],strings[-1]))
        strings.clear()
if not entries or len(dict(entries))!=len(entries):
    raise ValueError("No unique property table found")
lines=["// Generated from stock IsoPropertyType by tools/StockPropertyInventory.py.",
       "constexpr StockEntry stockPropertyTypes[] = {"]
lines.extend("    {"+json.dumps(name)+", "+json.dumps(key)+"}," for name,key in entries)
args.out.write_text("\n".join(lines+["};",""]),encoding="utf-8")
print(len(entries),"property names")
