import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # render.py and fonts.py live next to this file
os.chdir(HERE)             # outputs go to tools/mockups/out/ (gitignored)
from render import Canvas, ctext, rtext, tw, led_preview, F3, F5, W, H
from PIL import Image
# wider M / W so callsigns read clearly
F3['M']=["#...#","##.##","#.#.#","#...#","#...#"]
F3['%']=["#.#","..#",".#.","#..","#.#"]
F5[',']=[".",".",".",".",".","#","#"]
F3['W']=["#...#","#...#","#.#.#","##.##","#...#"]
import os
os.makedirs('out',exist_ok=True)
AMB=(255,150,0); GRN=(0,210,70); RED=(235,20,35); YEL=(255,205,0); WHT=(230,230,230)
GRY=(140,140,140); DGRY=(40,40,40); TEAL=(0,170,200); NAVY=(10,30,90); MAG=(220,60,220)

def clock():
    cv=Canvas(); cv.rect(0,0,63,8,NAVY); ctext(cv,"W2MXL",1,AMB,F5)
    ctext(cv,"21:34",10,WHT,F5,2)
    cv.text("UTC",1,26,TEAL); rtext(cv,"4:34P EST",62,26,GRY); return cv
def bands(sfi='152',k='2',rows=(("80-40","G","G"),("30-20","G","F"),("17-15","F","P"),("12-10","P","P"))):
    col={'G':GRN,'F':YEL,'P':RED}
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); cv.text("SFI"+sfi+" K"+k,1,1,WHT)
    cv.text("D",45,1,YEL); cv.text("N",56,1,TEAL)
    for i,(b,d,n) in enumerate(rows):
        y=8+i*6; cv.text(b,1,y,WHT); cv.rect(43,y,49,y+4,col.get(d,DGRY)); cv.rect(54,y,60,y+4,col.get(n,DGRY))
    return cv
def onair(on=True):
    cv=Canvas(); cv.rect(0,0,63,11,RED if on else DGRY); ctext(cv,"ON AIR",2,WHT,F5)
    ctext(cv,"14.074",14,AMB,F3,2); cv.text("FT8",1,27,GRN); rtext(cv,"20M TX",62,27,WHT if on else GRY); return cv
def decodes():
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); cv.text("FT8 20M",1,1,AMB); rtext(cv,"RX",62,1,GRN)
    lines=[("CQ JA1XYZ PM95",GRN),("W2MXL K9ABC -12",YEL),("CQ DX EA8AB IL18",MAG),("K1ABC W9XYZ R-07",GRY)]
    for i,(t,c) in enumerate(lines): cv.text(t,0,8+i*6,c)
    return cv
def pota():
    cv=Canvas(); cv.rect(0,0,63,6,(0,90,30)); ctext(cv,"POTA SPOT",1,WHT)
    ctext(cv,"K-1234",9,GRN,F5); ctext(cv,"N1ABC  NY",18,WHT); ctext(cv,"14.062 CW",25,AMB); return cv
screens={'clock':clock(),'bands':bands(),'onair':onair(),'decodes':decodes(),'pota':pota()}
for n,c in screens.items():
    c.img.save(f'out/{n}_raw.png'); led_preview(c).save(f'out/{n}.png')
names=list(screens)
sheet=Image.new('RGB',(650*3,330*2),(50,50,50))
for i,n in enumerate(names): sheet.paste(Image.open(f'out/{n}.png'),((i%3)*650,(i//3)*330))
sheet.save('out/ham_sheet.png')
# ON AIR blink gif
fr=[led_preview(onair(True)).convert('P',palette=Image.ADAPTIVE,colors=48),led_preview(onair(False)).convert('P',palette=Image.ADAPTIVE,colors=48)]
fr[0].save('out/onair.gif',save_all=True,append_images=fr[1:],duration=[600,400],loop=0)
print('ok')

# ---- additional screens ----
def boot(stage=2):
    cv=Canvas(); calls=["WN2MXL","WA2MXL","W2MXL"]
    for i,c in enumerate(calls):
        col = AMB if i==stage else (70,70,70)
        ctext(cv,c,1+i*9,col,F5)
    cv.text("SINCE 1969",1,27,TEAL) if False else ctext(cv,"LICENSED 1969",27,GRY)
    return cv
MOON=(230,230,200); NIGHT=(30,10,60); GOBAR=(0,70,30); NOGOBAR=(90,10,15)
# alert header bars at 35 % (Bills lesson: header bars at 35 %), flashing against black
RED35=(82,7,12); AMB35=(89,52,0)

# ---- icons (the firmware's icon tables are generated from these by firmware/tools/gen_icons.py) ----
CLOUD_PTS=[(1,2),(2,1),(3,0),(4,0),(5,0),(6,1),(7,1),(8,0),(9,0),(10,1),(11,2),(0,3),(12,3)]
def cloud(cv,x,y,c=WHT):
    """The weather_now mockup cloud, 13x6, top-left (x, y)."""
    for dx,dy in CLOUD_PTS: cv.set(x+dx,y+dy,c)
    cv.rect(x,y+3,x+12,y+5,c)
def sun(cv,cx,cy,big=False):
    r=3 if big else 2
    for y in range(-r,r+1):
        for x in range(-r,r+1):
            if x*x+y*y<=r*r+1: cv.set(cx+x,cy+y,YEL)
    d=r+2; e=r+1
    for dx,dy in [(0,-d),(0,d),(-d,0),(d,0),(-e,-e),(e,-e),(-e,e),(e,e)]: cv.set(cx+dx,cy+dy,YEL)
def crescent(cv,cx,cy,r=4):
    for y in range(-r,r+1):
        for x in range(-r,r+1):
            if x*x+y*y<=r*r and (x-2)**2+(y+1)**2>r*r-2: cv.set(cx+x,cy+y,MOON)
# Weather icons, about 13x11 inside x 1..19, y 8..22 (origin = the mockup cloud's top-left, (3, 10)).
WX_KINDS=['clear_day','clear_night','partly_day','partly_night','cloudy','fog','drizzle','rain','snow','thunder']
def wx_icon(cv,kind,x=3,y=10):
    if kind=='clear_day': sun(cv,x+6,y+5,True)
    elif kind=='clear_night':
        crescent(cv,x+5,y+5,5); cv.set(x+12,y+1,WHT); cv.set(x+13,y+7,WHT)
    elif kind=='partly_day': sun(cv,x+4,y+3); cloud(cv,x+3,y+5)
    elif kind=='partly_night': crescent(cv,x+4,y+3,4); cloud(cv,x+3,y+5)
    elif kind=='cloudy': cloud(cv,x+2,y+1,GRY); cloud(cv,x,y+5)
    elif kind=='fog':
        for i,(a,b) in enumerate([(1,11),(0,12),(2,12),(1,10)]): cv.rect(x+a,y+1+i*3,x+b,y+1+i*3,GRY)
    elif kind=='drizzle':
        cloud(cv,x,y)
        for dx in (2,6,10): cv.set(x+dx,y+8,TEAL)
    elif kind=='rain':
        cloud(cv,x,y)
        for dx in (2,6,10): cv.set(x+dx,y+8,TEAL); cv.set(x+dx-1,y+10,TEAL)
    elif kind=='snow':
        cloud(cv,x,y)
        for cx in (2,10):
            for dx,dy in [(0,-1),(-1,0),(0,0),(1,0),(0,1)]: cv.set(x+cx+dx,y+9+dy,WHT)
        cv.set(x+6,y+10,WHT)
    elif kind=='thunder':
        cloud(cv,x,y,GRY)
        for yy,(a,b) in enumerate([(6,7),(5,6),(4,7),(5,6),(4,5)]): cv.rect(x+a,y+6+yy,x+b,y+6+yy,YEL)
# Forecast: one 5x5 block per day (mockup: yellow = clear, white = cloudy, teal = rain).
FC_KINDS=['clear','partly','cloudy','fog','drizzle','rain','snow','thunder']
def fc_block(cv,cx,y,kind):
    for j in range(5):
        for i in range(5):
            if kind=='clear': c=YEL
            elif kind=='partly': c=YEL if i+j<=3 else WHT
            elif kind=='cloudy': c=WHT
            elif kind=='fog': c=GRY if j%2==0 else (0,0,0)
            elif kind in ('drizzle','rain'): c=TEAL
            elif kind=='snow': c=WHT if (i+j)%2==0 else TEAL
            else: c=RED
            if c!=(0,0,0): cv.set(cx-2+i,y+j,c)
# Moon, 9x9 centred on (cx, cy). idx: 0 new, 1 waxing crescent, 2 first quarter, 3 waxing gibbous (the night_sky
# mockup), 4 full, 5-7 waning (mirror images). south=True mirrors (the lit side is on the left when waxing there).
def moon_icon(cv,cx,cy,idx,south=False):
    mirror = (idx>4) != south
    k = 8-idx if idx>4 else idx
    for y in range(-4,5):
        for x in range(-4,5):
            if x*x+y*y>16: continue
            xx = -x if mirror else x
            if k==0: c=DGRY
            elif k==1: c=MOON if (xx+2)**2+y*y>12 and xx>=0 else None
            elif k==2: c=MOON if xx>=0 else None
            elif k==3: c=None if ((xx+3)**2+y*y<=9 and xx<-1) else MOON
            else: c=MOON
            if c: cv.set(cx+x,cy+y,c)

# ---- weather and sky screens (defaults = the mockup inputs) ----
def weather_now(icon='rain',temp='34',unit='F',time='7:42P',wind='WNW 12',rh='RH 71'):
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); cv.text("WX NOW",1,1,WHT); rtext(cv,time,62,1,GRY)
    wx_icon(cv,icon)
    x=cv.text(temp,22,9,WHT,F5,2); cv.text(unit,x+1,9,GRY)
    cv.text(wind,1,27,GRY); rtext(cv,rh,62,27,GRY); return cv
def forecast(days=(("MON","38","27",'clear'),("TUE","33","22",'cloudy'),("WED","41","30",'rain'))):
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); ctext(cv,"FORECAST",1,WHT)
    for i,(d,h,l,k) in enumerate(days):
        cx=11+i*21; ctext(cv,d,9,GRY,cx=cx); fc_block(cv,cx,15,k); ctext(cv,h,21,WHT,cx=cx); ctext(cv,l,27,TEAL,cx=cx)
    return cv
def night_sky(cloud='CLOUD 12%',cloud_col=GRN,dark='DARK 6:52P',aurora='AURORA LOW',aurora_col=GRY,moon=3,
              south=False,go='IMAGING: GO',bar=GOBAR):
    cv=Canvas(); cv.rect(0,0,63,6,NIGHT); ctext(cv,"NIGHT SKY",1,WHT)
    moon_icon(cv,56,13,moon,south)
    cv.text(cloud,1,9,cloud_col); cv.text(dark,1,15,WHT); cv.text(aurora,1,21,aurora_col)
    cv.rect(0,26,63,31,bar); ctext(cv,go,27,WHT); return cv
def sun_moon(rise='7:15A',set_='4:33P',gray='3:50-5:04P',moon='27% WAXING',idx=1,south=False):
    """Design in style (no mockup): label column in color, values in white from x=21, moon picture at the right.
    Defaults = FN20 (square center) on 2026-12-14 at 3:00 PM EST: sunrise, sunset, the evening grayline window (sun
    at +6 deg to civil dusk) and the moon, as core/astro computes them."""
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); ctext(cv,"SUN AND MOON",1,WHT)
    moon_icon(cv,56,13,idx,south)
    for y,(lab,col,val) in zip((9,15,21,27),(("RISE",YEL,rise),("SET",AMB,set_),("GRAY",TEAL,gray),("MOON",MOON,moon))):
        cv.text(lab,1,y,col); cv.text(val,21,y,WHT)
    return cv
def wrap(s,maxw=62,maxlines=3):
    lines=[]
    for w in s.split():
        if lines and tw(lines[-1]+" "+w)<=maxw: lines[-1]+=" "+w
        else: lines.append(w)
    return lines[:maxlines]
def severe(event='WINTER STORM WARNING',until='UNTIL 6:00P TUE',col=RED,bar=RED35,on=True,header='WEATHER ALERT'):
    """Design in style: red for Extreme/Severe, amber for Moderate/Minor. The 35 % header bar flashes 600/400 ms."""
    cv=Canvas()
    if on: cv.rect(0,0,63,6,bar)
    ctext(cv,header,1,WHT)
    ls=wrap(event); y0=9+(3-len(ls))*3
    for i,l in enumerate(ls): ctext(cv,l,y0+i*6,WHT)
    ctext(cv,until,27,col); return cv
def space(kp='KP 6.3',g='G2',g_col=AMB,storm='MODERATE STORM',storm_col=AMB,flare='FLARE M1.2',r='R1',r_col=AMB,
          aurora='AURORA LOW',aurora_col=GRY,bar=AMB35,on=True):
    """Design in style: shown while Kp >= the alert threshold or a flare >= the alert class; header flashes."""
    cv=Canvas()
    if on: cv.rect(0,0,63,6,bar)
    ctext(cv,"SPACE WEATHER",1,WHT)
    cv.text(kp,1,9,WHT); rtext(cv,g,62,9,g_col)
    cv.text(storm,1,15,storm_col)
    cv.text(flare,1,21,WHT); rtext(cv,r,62,21,r_col)
    cv.text(aurora,1,27,aurora_col); return cv
def logbook():
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); ctext(cv,"LOGBOOK",1,AMB)
    ctext(cv,"9842",9,WHT,F5,2) if False else ctext(cv,"9,842",9,WHT,F5)
    ctext(cv,"QSOS",17,GRY); ctext(cv,"158 TO 10K",23,GRN)
    # progress bar
    cv.rect(2,30,61,30,DGRY); cv.rect(2,30,2+int(59*0.9842),30,GRN); return cv
more={'boot':boot(),'weather_now':weather_now(),'forecast':forecast(),'night_sky':night_sky(),'logbook':logbook()}
for n,c in more.items():
    c.img.save(f'out/{n}_raw.png'); led_preview(c).save(f'out/{n}.png')
sheet=Image.new('RGB',(650*3,330*2),(50,50,50))
for i,n in enumerate(more): sheet.paste(Image.open(f'out/{n}.png'),((i%3)*650,(i//3)*330))
sheet.save('out/ham_sheet2.png')
# boot animation
fr=[led_preview(boot(s)).convert('P',palette=Image.ADAPTIVE,colors=48) for s in (0,1,2)]
fr[0].save('out/boot.gif',save_all=True,append_images=fr[1:],duration=[900,900,1800],loop=0)

# ---- Phase 2 designs without a mockup ("design in style"): also written to assets/mockups as the design source
# for the firmware's golden tests (firmware/tools/gen_expected.py). ----
ASSETS=os.path.normpath(os.path.join(HERE,'..','..','assets','mockups'))
designs={'sun_moon':sun_moon(),'severe':severe(),'space':space()}
for n,c in designs.items():
    c.img.save(f'out/{n}_raw.png'); led_preview(c).save(f'out/{n}.png')
    c.img.save(f'{ASSETS}/raw/{n}_raw.png'); led_preview(c).save(f'{ASSETS}/led/{n}.png')
for n,fn in (('severe',severe),('space',space)):
    fr=[led_preview(fn(on=True)).convert('P',palette=Image.ADAPTIVE,colors=48),led_preview(fn(on=False)).convert('P',palette=Image.ADAPTIVE,colors=48)]
    fr[0].save(f'{ASSETS}/raw/{n}.gif',save_all=True,append_images=fr[1:],duration=[600,400],loop=0)
# icon sheet: every weather icon, forecast block and moon phase (out/icons.png, for review)
ic=Canvas()
for i,k in enumerate(WX_KINDS): wx_icon(ic,k,1+(i%5)*13,1+(i//5)*12)
icons_led=led_preview(ic)
ic2=Canvas()
for i,k in enumerate(FC_KINDS): fc_block(ic2,4+i*8,2,k)
for i in range(8): moon_icon(ic2,5+i*8,14,i)
for i in range(8): moon_icon(ic2,5+i*8,25,i,True)
sheet=Image.new('RGB',(650,660),(50,50,50)); sheet.paste(icons_led,(0,0)); sheet.paste(led_preview(ic2),(0,330))
sheet.save('out/icons.png')
