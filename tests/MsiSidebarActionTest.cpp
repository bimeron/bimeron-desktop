#include <QApplication>
#include <QToolButton>
#include <QMenu>
#include <QPointer>
int main(int argc,char** argv){
 QApplication app(argc,argv);
 QMenu menu; QToolButton b; int restarted=0,picked=0;bool enrolled=false;
 auto rebuild=[&](bool eligible){
  b.hide();if(auto *previous=b.defaultAction())b.removeAction(previous);menu.clear();
  if(!eligible)return;
  QAction *a=menu.addAction("Update Desktop from MSI...");
  b.setDefaultAction(a);b.show();
  QObject::connect(a,&QAction::triggered,[&]{if(enrolled)++picked;else ++restarted;});
 };
 rebuild(false);if(!b.isHidden()||b.defaultAction())return 1;
 rebuild(true);if(b.defaultAction()!=menu.actions().front())return 2;
 b.click();if(restarted!=1||picked)return 3;
 for(int i=0;i<32;++i){
  QPointer<QAction> previous=b.defaultAction();rebuild(true);
  if(previous || b.actions().size()!=1 || menu.actions().size()!=1 || b.defaultAction()!=menu.actions().front())return 6;
 }
 QPointer<QAction> beforeRemoval=b.defaultAction();rebuild(false);
 if(beforeRemoval || !b.actions().empty() || !menu.actions().empty())return 7;
 enrolled=true;rebuild(true);b.click();if(picked!=1||restarted!=1)return 4;
 rebuild(false);b.click();return !b.isHidden()||b.defaultAction()||picked!=1||restarted!=1?5:0;
}
