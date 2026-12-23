// 直接执行适配器的命令脚本和编辑事务，只替代宿主提供的 Builder 对象。
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../../app/engine/onlyoffice_engine_adapter_native.cpp'), 'utf8').replace(/\r\n/g, '\n')
    .replace(/\)JS"\s*R"JS\(/g, ''); // MSVC 长字符串分段拼接
const styles = JSON.parse(fs.readFileSync(0, 'utf8'));
const scenario = process.argv[2];

function script(name) {
    const marker = name + ' = R"JS(';
    const start = source.indexOf(marker);
    assert.notEqual(start, -1, name);
    const end = source.indexOf(')JS"', start);
    assert.ok(end > start);
    return source.slice(start + marker.length, end);
}
const noop = () => {};
const empty = () => [];
const call = fn => fn();
function execute(name, args, builder, slide = false) {
    const api = {runBuilderScript:call, _beforeEvalCommand:noop, _afterEvalCommand:call, onEndBuilderScript:call};
    const asc = {Slide:{Api:builder}};
    const code = [script('kEditHelpers'), script(slide ? 'kSlideHelpers' : 'kStructureHelpers'), script(name)].join('\n');
    const fn = new Function('args','api','window','AscBuilder','AscCommon','B','logic','reply',code);
    let result;
    fn(args,api,{AscBuilder:asc},asc,{History:{Is_LastPointEmpty:()=>false}},builder,{},(ok,key,value)=>{
        assert.ok(ok, key + JSON.stringify(value));
        result = value;
    });
    assert.ok(result);
    return result;
}

if (scenario === 'word') {
    const calls = [];
    const range = {SetFontSize:n=>calls.push(['size',n]), GetText:()=>'第三段，测选区固定行距。'};
    const paragraph = {GetClassType:()=>'paragraph', GetRange:()=>range,
        GetParaPr:()=>({SetSpacingLine:(n,rule)=>calls.push(['line',n,rule])}), SetStyle:noop};
    const heading = {...paragraph, GetParaPr:()=>({GetOutlineLvl:()=>1,GetStyle:()=>({GetName:()=>'Heading 1'})}),
        SetStyle:()=>assert.fail('标题被改成正文'), GetRange:()=>assert.fail('标题被改写')};
    range.GetAllParagraphs = ()=>[paragraph];
    const B = {GetDocument:()=>({GetElementsCount:()=>2, GetElement:i=>[paragraph,heading][i],
        GetRangeBySelect:()=>range, GetStyle:name=>name})};
    const format = {lineSpacingPt:28,fontSize:10.5};
    execute('kFormatParagraphsScript',{...format,paragraphs:'1'},B);
    assert.deepEqual(calls.splice(0),[['size',21],['line',560,'exact']]);
    execute('kFormatSelectionScript',format,B);
    assert.deepEqual(calls.splice(0),[['size',21],['size',21],['line',560,'exact']]);
    const result = execute('kFormatParagraphsScript',{...format,paragraphs:'all',style:'normal'},B);
    assert.equal(result.paragraphs,1);
    assert.deepEqual(calls,[['size',21],['line',560,'exact']]);
} else if (scenario === 'tableEnd') {
    const blocks = [{GetClassType:()=>'table',text:'这是一段测试正文。'}];
    let cursor = 0;
    const doc = {GetElementsCount:()=>blocks.length,GetElement:i=>blocks[i],
        Push:p=>blocks.push(p)>0,MoveCursorToEnd:()=>{cursor=blocks.length-1;}};
    const B = {GetDocument:()=>doc, CreateParagraph:()=>({GetClassType:()=>'paragraph',text:''})};
    const start = source.indexOf("if(pos==='end'){");
    assert.ok(start>0);
    const run = new Function('B','logic','reply',"var pos='end';\n"+source.slice(start,source.indexOf(')JS"',start))+"\nreturn pos;");
    assert.equal(run(B,{RemoveSelection:noop},()=>assert.fail()),'after');
    blocks[cursor].text+='第一段，测固定行距。';
    assert.equal(blocks.length,2);
    assert.equal(blocks[0].text,'这是一段测试正文。');
    assert.equal(blocks[1].text,'第一段，测固定行距。');
} else {
    const pages = [];
    const ppt = {GetSlidesCount:()=>pages.length,GetSlideByIndex:i=>pages[i],GetWidth:()=>12192000,GetHeight:()=>6858000,
        AddSlide:(s,i)=>pages.splice(i,0,s),RemoveSlides:(i,n)=>pages.splice(i,n),GetMaster:()=>null};
    function slide() {
        const shapes = [];
        return {shapes,GetNotesPage:()=>null,GetAllShapes:()=>shapes,GetAllDrawings:()=>shapes,
            GetAllTables:empty,GetAllCharts:empty,GetAllImages:empty,GetAllOleObjects:empty,
            RemoveAllObjects:noop,AddObject:s=>shapes.push(s),SetBackground(bg){this.bg=bg;}};
    }
    function shape(kind,w,h,fill) {
        const runs=[];
        const para={SetJc:noop,AddElement:r=>runs.push(r),GetElementsCount:()=>runs.length,
            GetElement:i=>runs[i],GetText:()=>runs.map(r=>r.text).join('')};
        const s={runs,w,h,fill,SetName:n=>s.name=n,GetName:()=>s.name,GetInternalId:()=>s.name,
            SetPosition:(x,y)=>Object.assign(s,{x,y}),GetPosX:()=>s.x,GetPosY:()=>s.y,GetWidth:()=>w,GetHeight:()=>h,
            SetShadow:noop,SetOutLine:noop,SetPaddings:noop,SetVerticalTextAlign:noop,SetFill:f=>s.fill=f,
            GetFill:()=>({GetType:()=>s.fill?'solid':'nofill',GetColor:()=>({GetHEX:()=>s.fill.slice(1)})}),
            GetDocContent:()=>({GetElementsCount:()=>1,GetElement:()=>para})};
        return s;
    }
    function run() {
        const r={AddText:t=>r.text=t,GetText:()=>r.text,SetText:t=>r.text=t,SetFontFamily:noop,SetFontSize:noop,
            SetBold:noop,SetColor:c=>r.color=c,SetFill:c=>r.color=c};
        return r;
    }
    const builder={GetPresentation:()=>ppt,CreateSlide:slide,CreateShape:shape,CreateRun:run,
        CreateRGBColor:(...c)=>'#'+c.map(x=>x.toString(16).padStart(2,'0')).join('').toUpperCase(),
        CreateNoFill:()=>null,CreateSolidFill:c=>c,CreateStroke:noop};
    pages.push(slide());
    const add = args=>execute('kStyledSlideScript',{visual:styles.steady,position:'end',...args},builder,true);
    add({layout:'metrics',title:'经营概览',replaceBlank:true,cards:[{label:'营收',value:'1200万'},{label:'毛利率',value:'38%'},{label:'客户数',value:'860'}]});
    assert.equal(pages.length,1);
    const bullets={layout:'bullets',title:'重点工作',points:['完成新版本发布','拓展两个新渠道']};
    add(bullets);
    const labels=()=>pages.map(p=>p.shapes.find(s=>s.name.includes(':pageLabel:')).runs[0].text);
    if (scenario==='pageLabels') {
        assert.deepEqual(labels(),['01 / 02','02 / 02']);
        add({...bullets,pageLabel:'重点工作'});
        assert.deepEqual(labels(),['01 / 03','02 / 03','重点工作']);
    } else {
        const args={operation:'slides.theme',palette:scenario};
        if (scenario==='darkKeynote') args.visual=styles.dark;
        if (scenario==='custom') {
            delete args.palette;
            Object.assign(args,{backgroundColor:'#FFFFFF',titleColor:'#FFFFFF',bodyColor:'#F8FAFC',accentColor:'#1D4DD8'});
            pages[0].shapes.find(s=>s.runs.length).fill='#1D4DD8';
        }
        execute('kSlideEditScript',args,builder,true);
        function lum(hex) {
            const [r,g,b]=hex.slice(1).match(/../g).map(v=>parseInt(v,16)/255).map(v=>v<=0.04045?v/12.92:((v+0.055)/1.055)**2.4);
            return 0.2126*r+0.7152*g+0.0722*b;
        }
        let checked=0, numbers=0, cards=0;
        for (const page of pages) page.shapes.forEach((s,i)=>{
            if (s.name.includes(':card:') && scenario==='darkTech') assert.equal(s.fill,'#1E293B');
            const x=s.x+s.w/2,y=s.y+s.h/2;
            const behind=page.shapes.slice(0,i).reverse().find(b=>b.fill&&b.x<=x&&x<=b.x+b.w&&b.y<=y&&y<=b.y+b.h);
            const base=s.fill||behind?.fill||page.bg;
            for (const r of s.runs) {
                const [lo,hi]=[lum(base),lum(r.color)].sort((a,b)=>a-b);
                assert.ok((hi+.05)/(lo+.05)>=4.5,[scenario,s.name,r.text,r.color,base].join(' '));
                if (s.name.includes(':number:') && behind) numbers++;
                if (behind?.name.includes(':card:')) cards++;
                checked++;
            }
        });
        assert.ok(checked>=10 && numbers>=2 && cards>=3,JSON.stringify({checked,numbers,cards}));
    }
}
