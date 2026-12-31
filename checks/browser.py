"""No live audio, device, network, credentials or user profiles."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import io, wave, os, sys, json, tempfile, subprocess, hashlib
ROOT=Path(__file__).resolve().parents[1]
DEST=Path(os.environ.get("BS_RESULTS") or tempfile.mkdtemp(prefix="bs-web-"))
DEST.mkdir(exist_ok=True,parents=True)
SITE=(ROOT/('BeatSync.html' if '--single' in sys.argv else 'docs/index.html')).as_uri()
PROFILE='high-fixed'
def sample(long=False):
    pcm=subprocess.check_output(['node','-e',"""const p=require('./docs/preview.js');
    process.stdout.write(Buffer.from(p.demo(195).buffer))"""],cwd=ROOT)
    data=io.BytesIO()
    if long:
        # Two complete pages and a final partial page at 12 kHz.
        pcm=b''.join(pcm[i:i+4]*2 for i in range(0,len(pcm),4))*3
    with wave.open(data,'wb') as s:
        s.setframerate(12000 if long else 6000);s.setnchannels(2);s.setsampwidth(2);s.writeframes(pcm)
    return dict(name='195 BPM — a very long label (test) <em>my set</em> 012345678901234567890123456789.wav',
                mimeType='audio/wav',buffer=data.getvalue())

def run(engine):
    cache=Path.home()/'Library/Caches/ms-playwright'
    exe=next(cache.glob('chromium_headless_shell-*/**/chrome-headless-shell' if engine.name=='chromium'
                        else 'webkit-*/pw_run.sh'),None)
    browser=engine.launch(headless=True,executable_path=str(exe) if exe else None,
                          args=['--mute-audio','--disable-audio-output'] if engine.name=='chromium' else [])
    page=browser.new_page(viewport={'width':1410,'height':1050},accept_downloads=True)
    page.set_default_timeout(6000)
    errors=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.on('request',lambda req:errors.append(req.url) if req.url.startswith(('http:','https:')) else None)
    page.add_init_script(path=ROOT/'checks/offline-player.js')
    def goto(query=""):
        page.goto(SITE+query)
        if errors:raise Exception(errors)
        page.wait_for_function("document.getElementById('position').innerText.includes('s')")
        assert page.evaluate("testAudio.attempts===0")
        page.evaluate("testAudio.capture()")
    def photo(label):
        page.screenshot(path=DEST/(engine.name+'-'+label+'.png'),full_page=True)
    def fit(width):
        page.set_viewport_size({'width':width,'height':980})
        bad=page.evaluate("""()=>[...document.querySelectorAll('button, .row, .choice, .screen, .buttons, .wrap, .metrics, .mix, .transport, .linekey, .monitor, .voices, .panel, .segments, .live, nav, dialog')].filter(e=>e.offsetWidth&&e.scrollWidth>e.clientWidth+2).map(e=>[e.id||e.className,e.scrollWidth-e.clientWidth])""")
        assert page.evaluate("document.documentElement.scrollWidth")<=width,(width,bad)
        assert not bad,(width,bad)
    try:
        goto()
        photo("default")
        # Verify the offline source and license links, including Blob downloads
        # in the standalone copy. Do not request an external site.
        assert page.evaluate("""() => [...document.links].every(a =>
          !a.hash || a.origin !== location.origin || a.pathname !== location.pathname ||
          document.getElementById(a.hash.slice(1)))""")
        for name in ('BeatSync-source.zip','LICENSE.txt','NOTICE.txt'):
            as_blob = '--single' in sys.argv or name.endswith('.zip')
            items = page.locator('a[download="' + name + '"]' if as_blob else 'a[href="' + name + '"]')
            assert items.count() == 1
            element = items.last
            if as_blob:
                assert element.get_attribute('href').startswith('blob:')
                with page.expect_download() as dl:
                    element.evaluate("a=>a.click()")
                assert dl.value.suggested_filename == name
                assert dl.value.path().read_bytes() == (ROOT/'docs'/name).read_bytes()
            else:
                assert (ROOT/'docs'/name).is_file()
        assert page.text_content('#state')=='Locked'
        assert abs(float(page.inner_text('#tempo'))-150)<.6
        for width in [1440,1280,1121,1060,1024,996,930,881,860,851,810,730,601,561,541,520,417,390,375,371,360,320]:
            fit(width)
            if width in (1280,390):photo(str(width))
        for width,height in [(1366,768),(1024,768),(820,650),(390,740)]:
            page.set_viewport_size(dict(width=width, height=height))
            if width>=1000:
                box=page.locator('#play').bounding_box()
                assert box['y']+box['height'] <= height
            if width==1366:
                photo('laptop')
                extra=page.locator('#install').bounding_box()
                assert extra['y']+extra['height'] <= height, extra
        fit(1250)
        page.click('label:has(#opt-high)')
        page.click('label:has(#opt-fixed)')
        assert page.inner_text('#summary')=='160–210 BPM / Steady'
        assert page.inner_text('#demoRead')=='190 BPM'
        page.locator('#demoBpm').focus()
        page.keyboard.press('Home')
        assert 'outside' in page.inner_text('#advice')
        page.locator('#file').set_input_files(sample())
        page.wait_for_function("document.getElementById('sourceLabel').textContent==='Local track'")
        assert not page.locator('#filename em').count()
        assert abs(float(page.inner_text('#tempo'))-195)<.6
        assert page.evaluate('testAudio.attempts===0')
        page.click('#play')
        page.wait_for_function('testAudio.current?.stems.length===1')
        result=page.evaluate('testAudio.render()')
        print(engine.name,'real graph, generated WAV',result,flush=True)
        assert result['bad']==0 and 0.02<result['peak']<1 and result['delta']<1e-5
        assert result['expected']==result['hits']>=16 and result['misses']==0
        assert result['maxMs'] < 1 and result['signal']>.02 and result['beat']>.005
        page.click('#play')
        assert page.inner_text('#play')=='Play'
        for width in (320,375,880,1280):fit(width)
        page.click('#compare summary')
        page.wait_for_selector('#comparison tr:nth-child(5)')
        assert page.locator('#comparison button').count()==5
        page.click('#comparison button[data-range=smart]')
        assert page.inner_text('#summary')=='80–210 BPM / Steady'
        page.click('#comparison button[data-range=high]')
        assert page.inner_text('#summary')=='160–210 BPM / Steady'
        for width in (320,390,1050,1280):fit(width)
        page.click('[data-color="pink"]')
        photo("local")
        page.locator('#seek').focus()
        page.keyboard.press('End')
        page.click('#method')
        assert page.locator('#previewHelp').get_attribute('open') is not None
        page.click('#backDemo')
        page.locator('#file').set_input_files(dict(name='broken.wav',mimeType='audio/wav',buffer=b'broken'))
        page.wait_for_function("document.getElementById('advice').classList.contains('problem') && !document.getElementById('pick').disabled")
        with page.expect_download() as d:
            page.click('#download')
        item=d.value
        assert item.suggested_filename=='beatsync-dn2.dkm'
        assert hashlib.sha256(item.path().read_bytes()).hexdigest()==page.evaluate("BeatSyncPackages['high-fixed'].sha256")
        page.click('#install')
        assert 'Web MIDI' in page.inner_text('#usbStatus')
        assert not page.is_visible('#connect')
        page.click('#finish')
        page.click('#reset')
        assert page.inner_text('#summary')=='80–210 BPM / Auto'
        goto('?range=high&mode=fixed')
        assert page.inner_text('#summary')=='160–210 BPM / Steady'
        page.add_script_tag(path=str(ROOT/'checks/card-fixture.cjs'))
        page.evaluate("""async()=>{
          const ports=()=>new Map([['x',{id:'test',name:'Digitone II',state:'connected'}]]);
          Object.defineProperty(navigator,'requestMIDIAccess',{value:async()=>({sysexEnabled:true,inputs:ports(),outputs:ports()})});
          window.card=await mockCard(Device,Transfer,Digikit).rig();
          window.releases=0;
          Transfer.open=async(_a,_p,cb)=>{window.lost=cb;return {session:card,close:async()=>{window.releases++;}}};
        }""")
        page.click('#install')
        page.click('#connect')
        page.wait_for_selector('#commit')
        assert page.inner_text('#finish')=='Disconnect'
        assert page.evaluate('card.writes.length+card.jobs.length')==0
        page.click('#commit')
        page.wait_for_selector('#activate')
        assert page.inner_text('#usbTitle')=='Installed and verified'
        assert page.evaluate('card.writes.length===1&&card.jobs.length===0')
        page.click('#activate')
        page.wait_for_function("document.getElementById('usbTitle').textContent==='BeatSync is running'")
        assert page.evaluate("card.jobs.length===1")
        assert page.evaluate("releases===1")
        page.click('#finish')
        page.click('#reset')
        page.click('#install')
        page.click('#connect')
        page.wait_for_selector('#backup')
        assert page.inner_text('#commit')=='Replace BeatSync'
        for w in [320,390,1140]:fit(w)
        photo('backup')
        with page.expect_download() as download:page.click('#backup')
        assert hashlib.sha256(download.value.path().read_bytes()).hexdigest()==page.evaluate("BeatSyncPackages['high-fixed'].sha256")
        page.click('#finish')
        assert page.evaluate("card.writes.length===1")
        page.wait_for_function("releases===2")
        page.click('#install');page.click('#connect');page.wait_for_selector('#commit')
        page.evaluate("lost(new Error('Cable disconnected'))")
        assert page.is_visible('#connect') and not page.is_visible('#commit')
        assert page.evaluate("card.writes.length===1")
        assert page.evaluate("releases===3")
        page.click('#connect');page.wait_for_selector('#commit')
        page.evaluate("Object.defineProperty(document,'hidden',{value:true,configurable:true});document.dispatchEvent(new Event('visibilitychange'))")
        assert page.evaluate("releases===4 && card.writes.length===1")
        assert page.is_visible('#connect') and not page.is_visible('#commit')
        assert 'released' in page.inner_text('#usbStatus')
        page.evaluate("delete document.hidden")
        page.click('#finish')
        goto('?range=constructor&mode=__proto__')
        assert page.inner_text('#summary')=='80–210 BPM / Auto'
        for rate,route,sound in [(44100,'stereo','offbeat'),(48000,'lr','offbeat'),(44100,'rl','onbeat'),(48000,'rl','offbeat'),(48000,'lr','onbeat')]:
            goto()
            page.evaluate('n=>{testAudio.seconds=9;testAudio.rate=n}',rate)
            page.click('#reset')
            page.click('#repeat')
            page.select_option('#channels',route)
            page.click('#'+sound)
            page.click('#play')
            page.wait_for_function('testAudio.current?.stems.length===1')
            result=page.evaluate('testAudio.render()')
            print(engine.name,rate,route,sound,result['hits'],result['expected'],result['maxMs'],result['delta'],flush=True)
            assert result['bad']==0 and 0.05<result['peak']<1 and result['delta']<2e-5,result
            assert result['hits']==result['expected']>15 and not result['misses'] and result['maxMs']<1,result
        goto()
        page.click('#play')
        page.wait_for_function('testAudio.current?.stems.length===1')
        before=page.evaluate('testAudio.trace()')
        page.click('#offbeat');page.select_option('#channels','lr')
        page.click('#click');page.select_option('#channels','rl')
        assert page.inner_text('#click')=='Snare off'
        page.click('#click');page.click('#onbeat')
        assert page.inner_text('#click')=='Click on'
        assert page.evaluate('testAudio.trace()')==before and page.evaluate('testAudio.current.stems.length')==1
        page.click('#install')
        assert page.evaluate("testAudio.current.state==='closed'")
        assert page.inner_text('#play')=='Play'
        page.click('#finish')
        goto()
        # Hardware help is static and navigable without playing anything,
        # requesting MIDI or working through a simulated instrument.
        assert page.locator('#tourButton,#tour,.lesson,#virtualDisplay,script[src*="tutorial"]').count()==0
        page.click('nav a[href="#hardware"]')
        assert len(page.locator('#hardware ol li').all_text_contents())==3
        assert 'FUNC' in page.inner_text('#hardware') and 'NO' in page.inner_text('#hardware')
        assert page.locator('.lights dt').all_text_contents()==['White','Blue','Green','Yellow','Purple']
        page.click('#installHelp')
        assert page.locator('#uploadHelp').get_attribute('open') is not None
        assert 'Shortcuts' in page.inner_text('#uploadHelp')
        page.click('#uploadHelp summary')
        page.click('#installHelp')
        assert page.locator('#uploadHelp').get_attribute('open') is not None
        page.click('#uploadHelp a[href="#send"]')
        assert page.url.endswith('#send')
        page.evaluate("""() => { for(const el of document.querySelectorAll('#help details')) el.open=true; }""")
        for w in (320,360,375,390,750,751,768,880,881,1024,1300):fit(w)
        for color in ('amber','blue','green','pink'):
            page.click('[data-color="'+color+'"]')
            assert page.get_attribute('html','data-phosphor')==color
            assert page.get_attribute('#colors [aria-pressed=true]','data-color')==color
        assert page.evaluate("testAudio.attempts===0 && !navigator.requestMIDIAccess")
        goto('?range=fast&mode=auto#uploadHelp')
        page.wait_for_selector('#uploadHelp[open]')
        assert page.inner_text('#summary')=='120–180 BPM / Auto'
        goto()
        for r,span in (('smart','80–210'),('fast','120–180'),('club','100–155'),('wide','80–180'),('high','160–210')):
            for speed,label in (('auto','Auto'),('vinyl','Vinyl'),('fixed','Steady')):
                page.click('label:has(#opt-'+r+')')
                page.click('label:has(#opt-'+speed+')')
                assert page.inner_text('#summary')==span+' BPM / '+label
                assert page.inner_text('#styleName')==page.inner_text('label:has(#opt-'+r+') strong')
                assert page.locator('#modes input:checked').input_value()==speed
                with page.expect_download() as download:
                    page.click('#download')
                assert hashlib.sha256(download.value.path().read_bytes()).hexdigest()==page.evaluate(
                    'k=>BeatSyncPackages[k].sha256',r+'-'+speed)
        assert page.evaluate("testAudio.attempts===0 && !navigator.requestMIDIAccess")
        goto()
        page.click('#click')
        assert 'Beat muted' in page.inner_text('#advice')
        page.click('#click')
        page.click('#offbeat')
        assert 'between kicks' in page.inner_text('#advice')
        assert page.get_attribute('#state','data-state')=='Locked'
        goto()
        page.evaluate("testAudio.denied=true")
        page.click('#play')
        assert page.is_visible('#playError') and page.inner_text('#play')=='Play'
        page.evaluate("testAudio.denied=false;testAudio.defer=true")
        page.click('#play')
        page.wait_for_function('typeof testAudio.unlock==="function"')
        page.click('#play')
        page.evaluate("testAudio.unlock()")
        assert page.evaluate("testAudio.current.stems.length===0")
        goto('?range=high')
        page.locator('#file').set_input_files(sample(long=True))
        page.wait_for_function("testAudio.track?.pages.length===3",timeout=18000)
        assert page.input_value('#timeInput')==''
        assert page.evaluate("testAudio.track.duration===96 && testAudio.attempts===0")
        for value in ('9:90','-2','5:00','∞',''):
            page.fill('#timeInput',value)
            page.press('#timeInput','Enter')
            assert page.is_visible('#playError')
        page.fill('#timeInput','0:39')
        page.press('#timeInput','Enter')
        assert not page.is_visible('#playError') and float(page.input_value('#seek'))==39
        page.click('#play')
        page.wait_for_function('testAudio.current.stems.length===2')
        trace=page.evaluate('testAudio.trace(0)')
        assert trace[0]['offset']==39 and abs(trace[1]['when']-trace[0]['when']-1)<1e-8
        # Advance only the virtual clock. Triggering onended must queue another
        # pair of stems on the original timeline without an extra user gesture.
        page.evaluate("()=>{let c=testAudio.current;c.currentTime=1.033;c.stems[0].node.onended()}")
        page.wait_for_function('testAudio.current.stems.length===3')
        trace=page.evaluate('testAudio.trace(0)')
        assert abs(trace[2]['when']-trace[0]['when']-41)<1e-8
        page.evaluate("()=>{let c=testAudio.current;c.currentTime=41.03;c.stems[1].node.onended();c.currentTime=57.03;c.stems[2].node.onended()}")
        assert page.inner_text('#play')=='Play' and float(page.input_value('#seek'))==96
        page.click('#play')
        page.wait_for_function('testAudio.current.stems.length===5')
        assert page.evaluate('testAudio.trace(0)[3].offset===0')
        page.click('#firstBeat')
        page.wait_for_function('testAudio.current.stems.length===7')
        assert page.evaluate('testAudio.trace(0)[4].stop.length===1')
        page.click('#rewind')
        page.wait_for_function('testAudio.current.stems.length===9')
        page.click('#repeat')
        page.wait_for_function('testAudio.current.stems.length===10')
        assert page.evaluate('testAudio.trace()[0].loop && testAudio.trace()[0].to===4')
        page.click('#backDemo')
        assert page.inner_text('#play')=='Play' and page.locator('#repeat').get_attribute('aria-pressed')=='false'
        assert not errors,errors
        print(engine.name,'passed. Offline analysis, layouts, profiles, download, USB review, consent, backup, disconnect.',flush=True)
    finally:
        if sys.exc_info()[0] is not None:
            try:
                print(engine.name, errors, page.url[:145],page.evaluate("""() => ['advice','usbStatus']
                    .map(id=>document.getElementById(id)?.textContent.slice(0,120))"""),flush=True)
                page.screenshot(path=DEST/(engine.name+'-error.png'),timeout=2500)
            except Exception as debug_error:
                print('Could not capture diagnostic',str(debug_error)[:120],flush=True)
        browser.close()
if __name__=='__main__':
    with sync_playwright() as pw:
        run(pw.chromium)
        run(pw.webkit)
