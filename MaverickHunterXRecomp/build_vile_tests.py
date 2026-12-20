"""Build a desktop-only probe using the existing translated Windows objects."""
import subprocess, os
from pathlib import Path
os.chdir(Path(__file__).resolve().parent)
p=Path("build/vile-test")
p.mkdir(exist_ok=True)
s=Path('host.c').read_text()
save=Path('savedata.h').read_text().replace('if(mode==8 && size==1536)', '''if(mode==4 && cap==36 && psp_mem_ptr(buf,36)) {
            FILE *fp=fopen("profile.bin","rb");
            require(fp && fread(psp_mem_ptr(buf,36),1,36,fp)==36,"test save");
            fclose(fp);printf("PROFILE %08x\\n",buf);
            memcpy(psp_mem_ptr(r_a0+76,10),"MMMHX0000",10);
            psp_write32(r_a0+124,36);
            save_result=0;
        } else if(mode==8 && size==1536)''')
st=Path('startup.h').read_text().replace('if(limit && ge_done>=limit)', '''static unsigned last=0;
        if(ge_done!=last && ge_done>=500){
            last=ge_done;
            static FILE *fp;
            if(!fp)fp=fopen("state.bin","wb");\n            require(fp!=NULL,"player trace");
            fwrite(&ge_done,4,1,fp);fwrite(psp_mem_ptr(0x22e9a0,0x400),0x400,1,fp);
            if(ge_done==1320 || ge_done==2400 || ge_done==limit){
                char name[64];sprintf(name,"ram%u.bin",ge_done);
                FILE *mem=fopen(name,"wb");require(mem!=NULL,"test snapshot");fwrite(psp_mem_ptr(0x220000,0x10000),1,0x10000,mem);fclose(mem);
            }
            if(!(ge_done%60))printf("DBG %u scene %u stage %u char %u\\n",ge_done,psp_read8(0x22eeb0),psp_read8(0x22384c),psp_read8(0x223851));
        }
        if(limit && ge_done>=limit)''')
s=s.replace('#include "savedata.h"',save).replace('#include "startup.h"',st)
(p/'test.c').write_text(s)
cmd=Path('link.cmd').read_text().replace('"%~dp0build"','"%~dp0.."').replace('..\\host.c','/I.. vile-test\\test.c').replace('MaverickHunterX.exe','vile-test\\test.exe').replace('rc /nologo image.rc || exit /b 1','')
(p/'test.cmd').write_text(cmd)

subprocess.run([str((p/'test.cmd').resolve())],check=True)
