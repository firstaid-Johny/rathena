// Map thread only. No player identifiers, packet bodies, or query text.
#include <common/fa_perf.hpp>
#include <cstdio>
#include <ctime>
#include <sstream>
#include <iomanip>
#include <locale>
#ifdef _WIN32
#include <psapi.h>
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace map_perf {
using namespace fa_perf;
static const char* names[PartCount] = {"ai","walk","attack","script","status","autosave","sql","monster_info"};
static Window current;
struct Report {
	Window sample;
	int online = 0;
	double seconds = 0, cpu_pct = 0, rss = 0;
	double out_mbps() const {return sample.sent * 8e-6 / seconds;}
	double in_mbps() const {return sample.received * 8e-6 / seconds;}
};
static Report last;
static bool log_ok = true;
static Time next_warning{};
static double thread_ms(){
#ifdef _WIN32
	FILETIME start,end,kernel,user;
	if (!GetThreadTimes(GetCurrentThread(),&start,&end,&kernel,&user)) return -1;
	auto ms_file=[](FILETIME v){return (4294967296.*v.dwHighDateTime+v.dwLowDateTime)/10000.;};
	return ms_file(kernel)+ms_file(user);
#elif defined(CLOCK_THREAD_CPUTIME_ID)
	timespec value{};
	if (clock_gettime(CLOCK_THREAD_CPUTIME_ID,&value)==0) return value.tv_sec*1000.+value.tv_nsec/1e6;
	return -1;
#else
	return -1;
#endif
}
static double memory_mib(){
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS counters{};
	if (K32GetProcessMemoryInfo(GetCurrentProcess(),&counters,sizeof counters))
		return counters.WorkingSetSize/1048576.;
#elif defined(__linux__)
	if(auto f=std::fopen("/proc/self/statm","r")){
		long pages=0;
		int result=std::fscanf(f,"%*d %ld",&pages);
		std::fclose(f);
		if(result==1)return pages*double(sysconf(_SC_PAGESIZE))/1048576.;
	}
#endif
	return -1;
}
static void reset(){
	current = Window{};
	current.cpu = thread_ms();
	activate(&current);
}
static Report snapshot(Time end){
	Report value;
	value.sample=current;
	value.online=map_usercount();
	value.seconds=std::max(0.001,ms(current.start,end)/1000.);
	double cpu=thread_ms();
	value.cpu_pct=cpu<0||current.cpu<0?-1:(cpu-current.cpu)/(10.*value.seconds);
	value.rss=memory_mib();
	return value;
}
static bool append(const Report& r){
	std::time_t now=std::time(nullptr);
	std::tm date{};
#ifdef _WIN32
	if(localtime_s(&date,&now)!=0)return false;
#else
	if(!localtime_r(&now,&date))return false;
#endif
	char path[80],stamp[32];
	std::strftime(path,sizeof(path),"log/performance-%Y-%m-%d.csv",&date);
	std::strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M:%S",&date);
	auto file=std::fopen(path,"ab");
	if(!file)return false;
	const auto& w=r.sample;
	std::ostringstream text;
	text.imbue(std::locale::classic());
	if(!std::fseek(file,0,SEEK_END)&&std::ftell(file)==0){
		text<<"time_local,seconds,online,main_cpu_pct,rss_mib,loops,work_avg_ms,work_p95_ms,work_max_ms,over20,over50,timer_total_ms,network_total_ms,late_max_ms,in_mbps,out_mbps,packet_writes,blocked,partial,backlog_peak_bytes";
		for(auto name:names) text<<','<<name<<"_calls,"<<name<<"_total_ms,"<<name<<"_max_ms";
		text<<'\n';
	}
	text<<std::fixed<<std::setprecision(3)<<stamp<<','<<r.seconds<<','<<r.online<<','<<r.cpu_pct<<','<<r.rss<<','<<w.work.calls
		<<','<<(w.work.calls?w.work.total/w.work.calls:0)<<','<<w.p95()<<','<<w.work.peak<<','<<w.over20<<','<<w.over50
		<<','<<w.timers.total<<','<<w.network.total<<','<<w.late.peak<<','<<r.in_mbps()<<','<<r.out_mbps()
		<<','<<w.packets<<','<<w.blocked<<','<<w.partial<<','<<w.pending;
	for(auto& part:w.part)text<<','<<part.calls<<','<<part.total<<','<<part.peak;
	text<<'\n';
	auto row=text.str();
	bool ok=std::fwrite(row.data(),1,row.size(),file)==row.size();
	return std::fclose(file)==0 && ok;
}
static void report(Time end){
	last=snapshot(end);
	auto& w=last.sample;
	if(end>=next_warning && (w.p95()>20 || w.work.peak>=100 || w.blocked || w.pending>=65536 || w.part[fa_perf::Sql].peak>=100)){
		ShowWarning("[Perf] users=%d work P95=%.1fms peak=%.1fms blocked=%.0f queue=%.0fKiB SQL max=%.1fms\n",
			last.online,w.p95(),w.work.peak,double(w.blocked),w.pending/1024.,w.part[fa_perf::Sql].peak);
		next_warning=end+std::chrono::seconds(60);
	}
	bool ok=append(last);
	if (!ok && log_ok) ShowWarning("[Perf] Cannot write log/performance-YYYY-MM-DD.csv. Check directory and disk space.\n");
	log_ok=ok;
	reset();
}
static void enable(){
#ifdef _WIN32
	_mkdir("log");
#else
	mkdir("log",0755);
#endif
	last=Report{};
	log_ok=true;
	next_warning=Time{};
	publish=report;
	reset();
}
}

void map_performance_start(){map_perf::enable();}

ACMD_FUNC(perf){
	using namespace map_perf;
	if(!sd || pc_get_group_level(sd)<99 || command[0]==charcommand_symbol) return -1;
	if(message && *message){
		if(!strcmpi(message,"off")){
			activate(nullptr);
			clif_displaymessage(fd,"Performance Monitor OFF");
			return 0;
		}
		if(!strcmpi(message,"on")||!strcmpi(message,"reset")){
			enable();
			clif_displaymessage(fd,"Performance Monitor ON - new 10s window. Previous CSV rows retained.");
			return 0;
		}
		clif_displaymessage(fd,"Usage: @perf [on|off|reset]");
		return 0;
	}
	if(!active){clif_displaymessage(fd,"Performance Monitor OFF. Use @perf on.");return 0;}
	auto r=last.seconds>0?last:snapshot(Clock::now());
	auto& w=r.sample;
	char buf[200];
	auto line=[&](const char* fmt,auto... values){std::snprintf(buf,sizeof(buf),fmt,values...);clif_displaymessage(fd,buf);};
	line("[Perf] %.1fs | online %d | main CPU %.1f%% | RAM %.1f MiB | CSV %s",r.seconds,r.online,r.cpu_pct,r.rss,!log_ok?"ERROR":last.seconds?"OK":"pending");
	line("Loop avg %.2f / P95 %.1f / max %.1f ms | >20ms %.0f/%.0f",w.work.calls?w.work.total/w.work.calls:0,w.p95(),w.work.peak,double(w.over20),double(w.work.calls));
	line("Timers %.1f ms | Socket + parse %.1f ms | max timer delay %.1f ms",w.timers.total,w.network.total,w.late.peak);
	line("In %.2f / Out %.2f Mbps | blocked %.0f | partial %.0f | queue peak %.1f KiB",r.in_mbps(),r.out_mbps(),double(w.blocked),double(w.partial),w.pending/1024.);
	for(int i=0;i<PartCount;i++) {
		auto& p=w.part[i];
		line("%s: %.0f calls | total %.2f ms | max %.2f ms",names[i],double(p.calls),p.total,p.peak);
	}
	return 0;
}


