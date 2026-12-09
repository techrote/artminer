"""CI/developer evidence helper; the shipped Windows product never uses Python.
All picture pixels come from the actual canonical C++ evaluator. Only the contact
sheet layout and numeric labels are composed here with Python's standard library.
"""
import argparse, base64, json, pathlib, re, shutil, struct, subprocess, zlib

DIGITS = {
 "0": ["111","101","101","101","111"], "1": ["010","110","010","010","111"],
 "2": ["111","001","111","100","111"], "3": ["111","001","111","001","111"],
 "4": ["101","101","111","001","001"], "5": ["111","100","111","001","111"],
 "6": ["111","100","111","101","111"], "7": ["111","001","001","001","001"],
 "8": ["111","101","111","101","111"], "9": ["111","101","111","001","111"],
}
def png_bytes(width, height, pixels):
    def chunk(kind, data):
        return struct.pack(">I",len(data))+kind+data+struct.pack(">I",zlib.crc32(kind+data)&0xffffffff)
    raw=b"".join(b"\0"+pixels[y*width*3:(y+1)*width*3] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,2,0,0,0))
            +chunk(b"IDAT",zlib.compress(raw,9))+chunk(b"IEND",b""))
def ppm(path):
    fields=path.read_bytes().split(b"\n",3)
    if len(fields)!=4 or fields[0]!=b"P6" or fields[2]!=b"255": raise ValueError("unexpected canonical PPM")
    width,height=map(int,fields[1].split())
    if len(fields[3])!=width*height*3: raise ValueError("PPM byte count mismatch")
    return width,height,fields[3]
def contact_sheet(items, destination, columns=4):
    size=items[0]["width"]; margin=12; footer=20
    width=columns*(size+margin)+margin
    rows=(len(items)+columns-1)//columns
    height=rows*(size+footer+margin)+margin
    pixels=bytearray(bytes((17,21,27))*(width*height))
    for i,item in enumerate(items):
        left=margin+(i%columns)*(size+margin)
        top=margin+(i//columns)*(size+footer+margin)
        w,h,data=ppm(pathlib.Path(item["ppm"]))
        if w!=size or h!=size: raise ValueError("contact sheet dimensions differ")
        for y in range(h):
            start=((top+y)*width+left)*3
            pixels[start:start+w*3]=data[y*w*3:(y+1)*w*3]
        for digit_at,digit in enumerate(f"{i+1:02d}"):
            for y,line in enumerate(DIGITS[digit]):
                for x,bit in enumerate(line):
                    if bit=="1":
                        for yy in range(2):
                            for xx in range(2):
                                p=((top+size+4+y*2+yy)*width+left+digit_at*10+x*2+xx)*3
                                pixels[p:p+3]=bytes((218,229,240))
    data=png_bytes(width,height,pixels); destination.write_bytes(data)
    return data
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--exe",required=True); parser.add_argument("--output",required=True)
    parser.add_argument("--dimension",type=int,default=144)
    args=parser.parse_args()
    root=pathlib.Path(__file__).resolve().parents[1]; output=pathlib.Path(args.output)
    output.mkdir(parents=True,exist_ok=False)
    records=[]
    for recipe in sorted((root/"examples/discovery").glob("*.amr")):
        dest=output/(recipe.stem+".ppm")
        command=[args.exe,"render",str(recipe),str(dest),str(args.dimension),str(args.dimension)]
        result=subprocess.run(command,text=True,capture_output=True)
        if result.returncode:
            records.append({"recipe":recipe.name,"error":result.stderr,"rendered":False})
            print("STUDY_REJECTED",recipe.name,result.stderr.strip())
            continue
        values=dict(re.findall(r"([a-z_]+)=([^ ]+)",result.stdout.strip()))
        width,height,data=ppm(dest)
        (output/(recipe.stem+".png")).write_bytes(png_bytes(width,height,data))
        shutil.copyfile(recipe,output/recipe.name)
        records.append({"recipe":recipe.name,"rendered":True,"ppm":str(dest),"width":width,"height":height,"receipt":values})
        print("STUDY_RENDERED",recipe.name,result.stdout.strip())
    good=[record for record in records if record["rendered"]]
    if not good: raise RuntimeError("no seed studies rendered")
    data=contact_sheet(good,output/"seed-studies.png")
    report={"kind":"canonical CPU seed studies; contact layout is presentation only",
            "source":subprocess.check_output(["git","rev-parse","HEAD"],cwd=root,text=True).strip(),
            "records":records,"contact_order":[record["recipe"] for record in good]}
    (output/"manifest.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
    print("ARTMINER_IMAGE_BEGIN seed-studies")
    print("ARTMINER_IMAGE_DATA "+base64.b64encode(data).decode("ascii"))
    print("ARTMINER_IMAGE_END seed-studies")
    print("STUDY_CONTACT_ORDER "+json.dumps(report["contact_order"]))
if __name__=="__main__": main()
