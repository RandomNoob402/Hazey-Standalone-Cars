#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <share.h>
#include <assert.h>

typedef uintptr_t Addr;
typedef struct {Addr car; unsigned id; int gear;} State;
static int change(State *s,Addr car,unsigned id,int g,int max){
    if(!car || max<1 || max>16 || g<1 || g>max){*s=(State){0};return 0;}
    int last=(s->car==car && s->id==id)?s->gear:0;
    *s=(State){car,id,g};
    return last==0 || last==g ? 0 : (g>last ? 1 : -1);
}
// A rapid run of downshifts produces only its first blip.
// Every downshift extends the quiet period, including suppressed ones.
typedef struct {Addr car; unsigned id; ULONGLONG until;} DownRun;
static int audible(DownRun *run,State now,int direction,ULONGLONG ms){
    if(!direction)return 0;
    if(direction>0){*run=(DownRun){0};return 1;}
    int play=run->car!=now.car || run->id!=now.id || ms>=run->until;
    *run=(DownRun){now.car,now.id,ms+700};
    return play;
}
static int readLocal(Addr a,void *dst,size_t n){
    SIZE_T got=0;
    return a>=65536 && a<0x800000000000ULL-n &&
        ReadProcessMemory(GetCurrentProcess(),(LPCVOID)a,dst,n,&got) && got==n;
}
static Addr ptr(Addr a){Addr v=0;return readLocal(a,&v,sizeof v)?v:0;}
static unsigned word(Addr a){unsigned v=0;return readLocal(a,&v,sizeof v)?v:0;}
// GTA VI 1.0.2.1: same component tables as the player vehicle and gear-count natives.
static Addr component(Addr table,unsigned id,int slot){
    unsigned width=word(table);
    Addr rows=ptr(table+12),pools=ptr(table+28);
    if(width<=(unsigned)slot || width>4096 || !rows || !pools)return 0;
    uint16_t index;
    if(!readLocal(rows+2*((id&0x1ffff)*width+slot),&index,2)||index==65535)return 0;
    Addr start=ptr(pools+16*slot),stride=ptr(pools+16*slot+8);
    if(!start||!stride||stride>0x100000)return 0;
    return start+stride*index;
}
static Addr vehicleModel;
static State current(Addr base){
    State none={0};
    Addr ped=ptr(base+0xab56e38);
    if(!ped)return none;
    unsigned pid=word(ped+0x9c);
    if((pid&0x3e0000)!=0x60000)return none;
    Addr seat=component(base+0xabbeecc,pid,0x47);
    if(!seat)return none;
    unsigned flags=word(seat+0x10);
    Addr car=(flags&0x20)?ptr(seat+0x898):(flags&0x800)?ptr(seat+0x8e8):0;
    if(!car || (word(car+0x30)&0xfe)!=2)return none;
    unsigned id=word(car+0x9c);
    if((id&0x3e0000)!=0x40000)return none;
    Addr model=ptr(car+0x20);
    if(!model || !(vehicleModel=ptr(model+0x60)))return none;
    Addr box=component(base+0xabbdfe4,id,0x10);
    if(!box)return none;
    int g=(int)word(box+0xd4),max=(int)word(box+0xe4);
    if(max<1||max>16||g>max||g<1||word(car+0x9c)!=id||ptr(base+0xab56e38)!=ped)return none;
    return (State){car,id,g};
}
#ifndef TEST
static wchar_t root[MAX_PATH],logpath[MAX_PATH];
static void report(const char *msg,int a,int b){
    FILE *f=_wfsopen(logpath,L"a",_SH_DENYNO);
    if(f){fprintf(f,"%s %d -> %d\n",msg,a,b);fclose(f);}
}
// The game that runs in this process, whatever name or launcher it has. A launcher may add its own parts behind the
// game, so it can be bigger. A copy of the file that something only reads has no code that can run at 0x8EC200.
static Addr image(void){
    MEMORY_BASIC_INFORMATION q,c;uint8_t *p=0;
    while(VirtualQuery(p,&q,sizeof q)){
        uint8_t *b=q.BaseAddress,*next=b+q.RegionSize;
        if(q.State==MEM_COMMIT && q.BaseAddress==q.AllocationBase && !(q.Protect&(PAGE_NOACCESS|PAGE_GUARD)) && q.RegionSize>=0x400){
            unsigned pe=(word((Addr)b)&0xffff)==0x5a4d?word((Addr)b+60):0;
            if(pe && pe<0x300 && word((Addr)b+pe)==0x4550 && word((Addr)b+pe+8)==0x6af783d4 && word((Addr)b+pe+80)>=184995840 &&
               VirtualQuery(b+0x8ec200,&c,sizeof c) && c.State==MEM_COMMIT && (c.Protect&0xf0))return (Addr)b;
        }
        if(next<=p)break;
        p=next;
    }
    return 0;
}
static short pcm[4][9600];
static WAVEHDR clips[4];
static int prepare(HWAVEOUT dev,int i){
    wchar_t file[MAX_PATH];swprintf(file,MAX_PATH,L"%lsscripts\\hazey_audio\\%016llX\\%ls%d.wav",root,(unsigned long long)vehicleModel,i<2?L"dsg":L"down",1+i%2);
    FILE *f=_wfopen(file,L"rb");if(!f)return 0;
    unsigned char hdr[44];unsigned bytes=0;
    if(fread(hdr,1,44,f)==44 && !memcmp(hdr,"RIFF",4)&&!memcmp(hdr+36,"data",4))memcpy(&bytes,hdr+40,4);
    int ok=bytes>0 && bytes<=sizeof pcm[i] && fread(pcm[i],1,bytes,f)==bytes;
    fclose(f);if(!ok)return 0;
    unsigned frames=bytes/2;
    for(unsigned j=0;j<frames;j++)pcm[i][j]=(short)(pcm[i][j]*0.64);
    clips[i].lpData=(LPSTR)pcm[i];clips[i].dwBufferLength=bytes;
    return waveOutPrepareHeader(dev,&clips[i],sizeof(WAVEHDR))==MMSYSERR_NOERROR;
}
static DWORD WINAPI run(void *unused){
    (void)unused;
    Addr base=0;
    for(int i=0;i<1200&&!base;i++){Sleep(500);base=image();}
    if(!base){report("game 1.0.2.1 not found",0,0);return 0;}
    report("HazeyGear 0.7.2 ready",0,0);
    HWAVEOUT dev=NULL;
    WAVEFORMATEX fmt={WAVE_FORMAT_PCM,1,48000,96000,2,16,0};
    Addr loaded=0;int ready=0;State s={0};DownRun runState={0};unsigned toggle[2]={0};
    for(;;){
        Sleep(s.car?10:60);
        State now=current(base);
        if(!now.car){s=(State){0};continue;}
        if(loaded!=vehicleModel){
            s=(State){0};runState=(DownRun){0};ready=0;
            if(dev){
                waveOutReset(dev);
                for(int i=0;i<4;i++)if(clips[i].dwFlags & WHDR_PREPARED){
                    if(waveOutUnprepareHeader(dev,&clips[i],sizeof(WAVEHDR)))return 0;
                }
                memset(clips,0,sizeof clips);
            }
            loaded=vehicleModel;
            wchar_t path[MAX_PATH];
            swprintf(path,MAX_PATH,L"%lsscripts\\hazey_audio\\%016llX\\dsg1.wav",root,(unsigned long long)loaded);
            if(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES)continue;
            if(!dev && waveOutOpen(&dev,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)){report("Audio error",0,0);return 0;}
            ready=1;
            for(int i=0;i<4;i++)if(!prepare(dev,i)){ready=0;report("WAV error",i,0);break;}
        }
        if(!ready)continue;
        int last=s.gear;
        if(!last)report("WAV connected",0,now.gear);
        int direction=change(&s,now.car,now.id,now.gear,16);
        if(!direction)continue;
        if(!audible(&runState,now,direction,GetTickCount64())){
            report("Terug stil",last,now.gear);
            continue;
        }
        int down=direction<0,idx=2*down+(toggle[down]++&1);
        MMRESULT result=waveOutWrite(dev,&clips[idx],sizeof(WAVEHDR));
        report(result?"Audiofout":down?"Terug":"Omhoog",last,now.gear);
    }
}
BOOL WINAPI DllMain(HINSTANCE h,DWORD reason,LPVOID unused){
    (void)unused;
    if(reason==DLL_PROCESS_ATTACH){
        DWORD n=GetModuleFileNameW(h,root,MAX_PATH);
        if(!n||n>MAX_PATH-88)return FALSE;
        wchar_t *slash=wcsrchr(root,L'\\');if(!slash)return FALSE;
        *slash=0;
        swprintf(logpath,MAX_PATH,L"%ls\\HazeyGear.log",root);
        slash=wcsrchr(root,L'\\');if(!slash)return FALSE;
        slash[1]=0;
        HANDLE thread=CreateThread(NULL,0,run,NULL,0,NULL);
        if(!thread)return FALSE;
        CloseHandle(thread);
    }
    return TRUE;
}
#endif
