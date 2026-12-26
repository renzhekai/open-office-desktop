// The one undoable step every change runs in (the way the editor runs a plugin command:
// runBuilderScript opens it, _afterEvalCommand recalculates and redraws, onEndBuilderScript
// closes it). Shared by the text, spreadsheet and presentation commands.
var rgb=function(hex){var h=String(hex).replace('#','');return [parseInt(h.slice(0,2),16),parseInt(h.slice(2,4),16),parseInt(h.slice(4,6),16)];};
var bool=function(v){return v===true||v==='true';};
var has=function(v){return v!==undefined&&v!==null&&v!=='';};
var edit=function(change,code,afterEval){var settled=false,finish=function(ok,c,v){if(settled)return;settled=true;reply(ok,c,v);};
  var guard=setTimeout(function(){finish(false,'editor_locked',null);},10000);
  api.runBuilderScript(function(){var value=null,error=null,details=null;api._beforeEvalCommand();
    try{value=change();}catch(e){details=e&&e.apiDetails;
      error='脚本执行失败';
      try{error=String((e&&e.message)||e).slice(0,200)||error;}catch(ignored){}
    }
    var end=function(){api.onEndBuilderScript(function(){clearTimeout(guard);
      if(error)finish(false,'edit_failed',details?Object.assign({error:error},details):error);
      else if(value&&value.refused)finish(false,value.refused,value);
      else{
        if(typeof afterEval==='function'){try{var post=afterEval(value);if(post){if(post.refused){finish(false,post.refused,post);return;}value=post;}}catch(ignored){}}
        finish(true,value&&value.code?value.code:code,value);
      }});};
    if(!AscCommon.History.Is_LastPointEmpty())api._afterEvalCommand(end);else end();},'');};
