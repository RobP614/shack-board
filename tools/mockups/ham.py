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
def bands():
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); cv.text("SFI152 K2",1,1,WHT)
    cv.text("D",45,1,YEL); cv.text("N",56,1,TEAL)
    rows=[("80-40",GRN,GRN),("30-20",GRN,YEL),("17-15",YEL,RED),("12-10",RED,RED)]
    for i,(b,d,n) in enumerate(rows):
        y=8+i*6; cv.text(b,1,y,WHT); cv.rect(43,y,49,y+4,d); cv.rect(54,y,60,y+4,n)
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
def weather_now():
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); cv.text("ROCHESTER",1,1,WHT) if False else cv.text("WX NOW",1,1,WHT); rtext(cv,"7:42P",62,1,GRY)
    # cloud icon
    for x,y in [(4,12),(5,11),(6,10),(7,10),(8,10),(9,11),(10,11),(11,10),(12,10),(13,11),(14,12),(3,13),(15,13)]: cv.set(x,y,WHT)
    cv.rect(3,13,15,15,WHT)
    for x in (5,9,13): cv.set(x,18,TEAL); cv.set(x-1,20,TEAL)
    cv.text("34",22,9,WHT,F5,2); cv.text("F",47,9,GRY)
    cv.text("WNW 12",1,27,GRY); rtext(cv,"RH 71",62,27,GRY); return cv
def forecast():
    cv=Canvas(); cv.rect(0,0,63,6,NAVY); ctext(cv,"FORECAST",1,WHT)
    days=[("MON","38","27",YEL),("TUE","33","22",WHT),("WED","41","30",TEAL)]
    for i,(d,h,l,c) in enumerate(days):
        cx=11+i*21; ctext(cv,d,9,GRY,cx=cx); cv.rect(cx-2,15,cx+2,19,c); ctext(cv,h,21,WHT,cx=cx); ctext(cv,l,27,TEAL,cx=cx)
    return cv
def night_sky():
    cv=Canvas(); cv.rect(0,0,63,6,(30,10,60)); ctext(cv,"NIGHT SKY",1,WHT)
    # moon icon (waxing gibbous)
    for y in range(-4,5):
        for x in range(-4,5):
            if x*x+y*y<=16 and not ((x+3)**2+y*y<=9 and x<-1): cv.set(56+x,13+y,(230,230,200))
    cv.text("CLOUD 12%",1,9,GRN); cv.text("DARK 6:52P",1,15,WHT); cv.text("AURORA LOW",1,21,GRY)
    cv.rect(0,26,63,31,(0,70,30)); ctext(cv,"IMAGING: GO",27,WHT); return cv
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
