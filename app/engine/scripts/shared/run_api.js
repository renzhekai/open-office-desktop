// 仅宿主编译脚本，源码以转义字符串传递。外层拒绝解析未授权的全局名称，
// 内层严格模式函数只接收四个实参。Builder 对象只开放公开方法，不透传内部字段。
var builder=window.AscBuilder && window.AscBuilder[args.family];
if(!builder || !builder.Api){reply(false,'editor_not_ready',null);return;}
edit(function(){
  var __steps=0, __t0=Date.now();
  function __step(){
    if(++__steps>5000 || (Date.now()-__t0)>3000)
      throw new Error('脚本步数或耗时超过安全上限，已中止执行');
  }
  __step.index=function(index){
    if(!Number.isSafeInteger(index))throw new Error('脚本下标必须是整数');
    return index;
  };
  var raw=new WeakMap(), views=new WeakMap(), missing=null;
  function distance(a,b){var row=[];for(var j=0;j<=b.length;j++)row[j]=j;for(var i=1;i<=a.length;i++){var prev=row[0];row[0]=i;for(var j=1;j<=b.length;j++){var old=row[j];row[j]=Math.min(row[j]+1,row[j-1]+1,prev+(a[i-1]===b[j-1]?0:1));prev=old;}}return row[b.length];}
  function candidates(v,k){var names=[],seen=Object.create(null);for(var p=v;p;p=Object.getPrototypeOf(p)){Object.getOwnPropertyNames(p).forEach(function(n){var d=Object.getOwnPropertyDescriptor(p,n);if(/^[A-Z][A-Za-z0-9_]*$/.test(n)&&d&&typeof d.value==='function'&&!seen[n]){seen[n]=true;names.push(n);}});}var key=k.toLowerCase();function score(n){var a=n.toLowerCase();return distance(a,key)-(a.indexOf(key)>=0||key.indexOf(a)>=0?8:0);}return names.sort(function(a,b){return score(a)-score(b)||a.localeCompare(b);}).slice(0,8);}
  function unwrap(v){
    if(typeof v==='function')throw new Error('不支持向编辑器传递回调');
    if(!v || typeof v!=='object')return v;
    if(raw.has(v))return raw.get(v);
    var copy=Array.isArray(v)?[]:Object.create(null);
    Object.keys(v).forEach(function(k){copy[k]=unwrap(v[k]);});
    return copy;
  }
  function expose(v){
    if(typeof v==='function')return undefined;
    if(!v || typeof v!=='object')return v;
    if(Array.isArray(v))return v.map(expose);
    if(views.has(v))return views.get(v);
    var view=new Proxy(Object.create(null),{
      get:function(_,k){
        if(typeof k!=='string'||!/^[A-Z][A-Za-z0-9_]*$/.test(k))return undefined;
        if(typeof v[k]!=='function'){missing={missingMethod:k,candidates:candidates(v,k)};return undefined;}
        return function(){return expose(v[k].apply(v,Array.prototype.map.call(arguments,unwrap)));};
      },
      set:function(){return false;}
    });
    raw.set(view,v); views.set(v,view);
    return view;
  }
  var scope=new Proxy(Object.create(null),{
    has:function(){return true;},
    set:function(){return false;}
  });
  var source='"use strict";\n'+args.script+'\n';
  var params='Api,doc,kind,__step,'+args.shadow;
  // 先独立校验函数体语法，确保用户代码不能改变外层词法作用域。
  Function(params,source);
  var run=Function('scope','with(scope){return function('+params+'){'+source+'};}')(scope);
  var Api=builder.Api;
  var doc=args.kind==='text'?Api.GetDocument():args.kind==='spreadsheet'?Api.GetActiveSheet():Api.GetPresentation();
  if(!doc)throw new Error('当前文档尚未就绪');
  var result;
  try{result=run(expose(Api),expose(doc),args.kind,__step);}catch(e){
    if(e instanceof TypeError){e.apiDetails=Object.assign({errorType:'TypeError'},missing);if(missing)e.message+=' 方法 '+missing.missingMethod+' 不存在，可用相近方法 '+missing.candidates.join(', ');}
    throw e;
  }
  if(Date.now()-__t0>3000)throw new Error('脚本步数或耗时超过安全上限，已中止执行');
  var value={summary:args.summary};
  if(typeof result==='string')value.result=result.slice(0,4096);
  else if(result && typeof result==='object' && !raw.has(result)){
    var count=0;
    var json=JSON.stringify(result,function(k,v){
      if(++count>256 || raw.has(v))throw new Error('请仅返回简短文本或简单对象');
      return typeof v==='string'?v.slice(0,4096):v;
    });
    if(json && json.length<=8192)value.result=JSON.parse(json);
  }
  return value;
},'run_api');
